/********************************************************************************
 * Copyright (c) 2026 Contributors to the Eclipse Foundation
 *
 * See the NOTICE file(s) distributed with this work for additional
 * information regarding copyright ownership.
 *
 * This program and the accompanying materials are made available under the
 * terms of the Apache License Version 2.0 which is available at
 * https://www.apache.org/licenses/LICENSE-2.0
 *
 * SPDX-License-Identifier: Apache-2.0
 ********************************************************************************/
// Slice 5 (v2 interfaces): many threads at the same time. The tests pass when nothing crashes,
// nothing waits forever, and the services that are not touched keep their data flowing.
// Run them many times (bazel test --runs_per_test=100) to find timing problems.

#include "score/dds_gateway/test/unit-test/network/SocomTransportTestUtils.h"

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <thread>
#include <vector>

namespace dds_gateway::network::test
{
namespace
{

constexpr service::EventId kDoorStatus = 1U;
constexpr service::EventId kImage = 1U;
constexpr std::chrono::milliseconds kStressTime{500};

/// Sends `cdr` on `index` until `stop` is set; counts the sends that succeeded.
void SendUntilStopped(SocomTransport& sender,
                      ServiceIndex index,
                      service::EventId event,
                      const std::vector<std::uint8_t>& cdr,
                      const std::atomic<bool>& stop,
                      std::atomic<int>& sent)
{
    while (!stop.load())
    {
        if (SendCdr(sender, index, event, cdr).has_value())
        {
            sent.fetch_add(1);
        }
        else
        {
            std::this_thread::yield();  // pool full or not offered: let the receiver catch up
        }
    }
}

/// Withdraws and offers `index` again and again, until `stop` is set or the transport refuses.
/// Each change waits until the peer has seen it (see the DISABLED test at the end for why).
void ToggleUntilStopped(SocomTransport& sender,
                        ServiceIndex index,
                        HandlerCounts& peer,
                        const SdKey& key,
                        const std::atomic<bool>& stop,
                        std::atomic<int>& toggles)
{
    const int offers_seen = peer.CountOf(key, true);
    const int withdraws_seen = peer.CountOf(key, false);
    for (int cycle = 1; !stop.load(); ++cycle)
    {
        if (!sender.SendAvailability(index, false).has_value() ||
            !WaitUntil([&]() { return stop.load() || (peer.CountOf(key, false) == (withdraws_seen + cycle)); },
                       kLinkTimeout) ||
            !sender.SendAvailability(index, true).has_value() ||
            !WaitUntil([&]() { return stop.load() || (peer.CountOf(key, true) == (offers_seen + cycle)); },
                       kLinkTimeout))
        {
            return;  // refused (the transport was released) or the peer stopped answering
        }
        toggles.fetch_add(1);
    }
}

int CountMessagesOf(HandlerCounts& counts, const SdKey& key)
{
    int count{0};
    for (const auto& message : counts.Messages())
    {
        if (message.key == key)
        {
            ++count;
        }
    }
    return count;
}

TEST(SocomTransportStress, WithdrawingOneServiceNeverStallsTheOthers)
{
    // Three senders (two in gatewayd, one in ddsd), and one thread that withdraws and offers
    // rear_door again and again. front_door and camera must keep delivering data meanwhile.
    HandlerCounts ddsd_counts;
    HandlerCounts gatewayd_counts;
    const auto pair = StartLinkedPair(MakeTestConfig(), ddsd_counts, gatewayd_counts);
    ASSERT_NE(pair.ddsd, nullptr);
    ASSERT_NE(pair.gatewayd, nullptr);
    ASSERT_TRUE(OfferAndWaitForSubscriber(*pair.gatewayd, kFrontDoor, kDoorStatus));
    ASSERT_TRUE(OfferAndWaitForSubscriber(*pair.gatewayd, kRearDoor, kDoorStatus));
    ASSERT_TRUE(OfferAndWaitForSubscriber(*pair.ddsd, kCamera, kImage));

    std::atomic<bool> stop{false};
    std::atomic<int> front_sent{0};
    std::atomic<int> rear_sent{0};
    std::atomic<int> camera_sent{0};
    std::atomic<int> toggles{0};
    const auto door = Pattern(kDoorStatusBytes);
    const auto image = Pattern(kImageBytes);
    std::vector<std::thread> threads;
    threads.emplace_back([&]() { SendUntilStopped(*pair.gatewayd, kFrontDoor, kDoorStatus, door, stop, front_sent); });
    threads.emplace_back([&]() { SendUntilStopped(*pair.gatewayd, kRearDoor, kDoorStatus, door, stop, rear_sent); });
    threads.emplace_back([&]() { SendUntilStopped(*pair.ddsd, kCamera, kImage, image, stop, camera_sent); });
    threads.emplace_back([&]() { ToggleUntilStopped(*pair.gatewayd, kRearDoor, ddsd_counts, kRearDoorKey, stop, toggles); });

    // Measured while the toggling runs: the untouched services keep delivering.
    std::this_thread::sleep_for(kStressTime / 5);
    const int front_before = CountMessagesOf(ddsd_counts, kFrontDoorKey);
    const int camera_before = CountMessagesOf(gatewayd_counts, kCameraKey);
    std::this_thread::sleep_for(kStressTime);
    const int front_during = CountMessagesOf(ddsd_counts, kFrontDoorKey) - front_before;
    const int camera_during = CountMessagesOf(gatewayd_counts, kCameraKey) - camera_before;
    stop.store(true);
    for (auto& thread : threads)
    {
        thread.join();
    }

    EXPECT_GT(toggles.load(), 10);
    EXPECT_GT(front_during, 0);
    EXPECT_GT(camera_during, 0);
}

TEST(SocomTransportStress, OrderlyShutdownUnderLoad)
{
    // GatewayRuntime's shutdown order: stop ingress, stop the senders, release.
    // - Sending still works after StopIngressAndDrain(): the gateway withdraws during shutdown.
    // - ReleaseResources() waits for an offer/withdraw that is running, then refuses new ones.
    // (Senders must be stopped before the release: a Sample held across ReleaseResources()
    // would point into the destroyed binding; the transport cannot see it.)
    HandlerCounts ddsd_counts;
    HandlerCounts gatewayd_counts;
    const auto pair = StartLinkedPair(MakeTestConfig(), ddsd_counts, gatewayd_counts);
    ASSERT_NE(pair.gatewayd, nullptr);
    ASSERT_TRUE(OfferAndWaitForSubscriber(*pair.gatewayd, kFrontDoor, kDoorStatus));
    ASSERT_TRUE(OfferAndWaitForSubscriber(*pair.gatewayd, kRearDoor, kDoorStatus));

    std::atomic<bool> stop_sending{false};
    std::atomic<bool> stop_toggling{false};
    std::atomic<int> front_sent{0};
    std::atomic<int> toggles{0};
    const auto door = Pattern(kDoorStatusBytes);
    std::thread sender{[&]() { SendUntilStopped(*pair.gatewayd, kFrontDoor, kDoorStatus, door, stop_sending, front_sent); }};
    std::thread toggler{
        [&]() { ToggleUntilStopped(*pair.gatewayd, kRearDoor, ddsd_counts, kRearDoorKey, stop_toggling, toggles); }};
    // EXPECT, not ASSERT, from here on: an early return would destroy threads that still run.
    EXPECT_TRUE(WaitUntil([&]() { return (front_sent.load() > 0) && (toggles.load() > 0); }, kLinkTimeout));

    pair.gatewayd->StopIngressAndDrain();  // while sending and toggling
    const int sent_after_ingress_stop = front_sent.load();
    EXPECT_TRUE(WaitUntil([&]() { return front_sent.load() > (sent_after_ingress_stop + 10); }, kLinkTimeout));

    stop_sending.store(true);
    sender.join();
    pair.gatewayd->ReleaseResources();  // the toggler is still busy: a running offer/withdraw is waited for
    stop_toggling.store(true);          // ends a wait for the peer; its next call would be refused anyway
    toggler.join();

    const auto refused = pair.gatewayd->Allocate(kFrontDoor, kDoorStatus);
    EXPECT_FALSE(refused.has_value());
    EXPECT_TRUE(!refused.has_value() && IsGatewayError(refused.error(), ::dds::DdsGwError::PreconditionNotMet));
    EXPECT_TRUE(WaitUntil([&]() { return ddsd_counts.link_down.load() == 1; }, kLinkTimeout));
}

// DISABLED: reproduces a race in the gateway IPC binding; run it alone:
//   --gtest_filter='*RapidWithdrawAndOffer*' --gtest_also_run_disabled_tests
// Offers and withdraws WITHOUT waiting for the peer. The peer answers every offer with a
// Connect_service message, and nothing tells an old one from a new one. One that arrives after
// the next withdraw is added as a second connection of the same service, and the binding's own
// check stops the test program:
//   connection_metadata.hpp:153: is_mapping_present(): Assertion "Inconsistent mapping found for
//   client_id" failed.
// (2026-11-10: 7 of 10 runs stopped there with three busy senders; 0 of 6 without them. Builds
// without assert() keep running with an inconsistent table.)
TEST(SocomTransportStress, DISABLED_RapidWithdrawAndOfferKeepsTheBindingConsistent)
{
    HandlerCounts ddsd_counts;
    HandlerCounts gatewayd_counts;
    const auto pair = StartLinkedPair(MakeTestConfig(), ddsd_counts, gatewayd_counts);
    ASSERT_NE(pair.ddsd, nullptr);
    ASSERT_NE(pair.gatewayd, nullptr);
    ASSERT_TRUE(OfferAndWaitForSubscriber(*pair.gatewayd, kFrontDoor, kDoorStatus));
    ASSERT_TRUE(OfferAndWaitForSubscriber(*pair.gatewayd, kRearDoor, kDoorStatus));
    ASSERT_TRUE(OfferAndWaitForSubscriber(*pair.ddsd, kCamera, kImage));

    // The race needs load: three busy senders, as in the run that found it.
    std::atomic<bool> stop{false};
    std::atomic<int> sent{0};
    const auto door = Pattern(kDoorStatusBytes);
    const auto image = Pattern(kImageBytes);
    std::vector<std::thread> senders;
    senders.emplace_back([&]() { SendUntilStopped(*pair.gatewayd, kFrontDoor, kDoorStatus, door, stop, sent); });
    senders.emplace_back([&]() { SendUntilStopped(*pair.gatewayd, kRearDoor, kDoorStatus, door, stop, sent); });
    senders.emplace_back([&]() { SendUntilStopped(*pair.ddsd, kCamera, kImage, image, stop, sent); });

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{2};
    while (std::chrono::steady_clock::now() < deadline)
    {
        EXPECT_TRUE(pair.gatewayd->SendAvailability(kRearDoor, false).has_value());
        EXPECT_TRUE(pair.gatewayd->SendAvailability(kRearDoor, true).has_value());
        std::this_thread::sleep_for(std::chrono::milliseconds{2});
    }
    stop.store(true);
    for (auto& sender : senders)
    {
        sender.join();
    }
}

}  // namespace
}  // namespace dds_gateway::network::test
