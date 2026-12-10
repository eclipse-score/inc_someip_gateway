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
// Slice 3 (v2 interfaces): service availability in both directions. SendAvailability() offers or
// withdraws a service's server connector; the peer's availability handler reports it.
// Slice 4: data in both directions. Allocate() and SendSample() publish one event's CDR; the
// peer checks it against the service it arrived on and passes only the CDR to its data handler.

#include "score/dds_gateway/test/unit-test/network/SocomTransportTestUtils.h"

#include <gtest/gtest.h>

#include <atomic>
#include <cstdint>
#include <memory>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace dds_gateway::network::test
{
namespace
{

using ::dds::DdsGwError;

/// A prepared and started transport without a peer.
std::unique_ptr<SocomTransport> StartedOrFail(TransportRole role, const TransportConfig& config)
{
    auto transport = PreparedOrFail(role, config);
    if (transport == nullptr)
    {
        return nullptr;
    }
    RegisterNoOpHandlers(*transport);
    EXPECT_TRUE(transport->Start().has_value());
    return transport;
}

template <typename T>
void ExpectError(const score::Result<T>& result, DdsGwError code)
{
    ASSERT_FALSE(result.has_value());
    EXPECT_TRUE(IsGatewayError(result.error(), code));
}

/// True if `result` failed with a user message that contains `text`.
template <typename T>
bool FailedWith(const score::Result<T>& result, std::string_view text)
{
    return !result.has_value() && (result.error().UserMessage().find(text) != std::string_view::npos);
}

constexpr service::EventId kDoorStatus = 1U;  // front_door and rear_door: 32-byte bound
constexpr service::EventId kDoorConfig = 2U;  // front_door only: 80-byte bound
constexpr service::EventId kImage = 1U;       // camera: 1000-byte bound

// -----------------------------------------------------------------------------------------------
// SendAvailability(): the rules, checked without a peer.
// -----------------------------------------------------------------------------------------------

TEST(SocomTransportAvailability, IsRefusedBeforeStart)
{
    const auto gatewayd = PreparedOrFail(TransportRole::kGatewayd, MakeTestConfig());
    ASSERT_NE(gatewayd, nullptr);

    ExpectError(gatewayd->SendAvailability(kFrontDoor, false), DdsGwError::PreconditionNotMet);
}

TEST(SocomTransportAvailability, RejectsAnInvalidIndex)
{
    const auto gatewayd = StartedOrFail(TransportRole::kGatewayd, MakeTestConfig());
    ASSERT_NE(gatewayd, nullptr);

    ExpectError(gatewayd->SendAvailability(kCamera + 1U, false), DdsGwError::BadParameter);
}

TEST(SocomTransportAvailability, RejectsAServiceThisDaemonOnlyReceives)
{
    const auto config = MakeTestConfig();
    const auto gatewayd = StartedOrFail(TransportRole::kGatewayd, config);
    const auto ddsd = StartedOrFail(TransportRole::kDdsd, config);
    ASSERT_NE(gatewayd, nullptr);
    ASSERT_NE(ddsd, nullptr);

    ExpectError(gatewayd->SendAvailability(kCamera, false), DdsGwError::BadParameter);
    ExpectError(ddsd->SendAvailability(kFrontDoor, false), DdsGwError::BadParameter);
}

TEST(SocomTransportAvailability, AnOfferNeedsTheLinkButAWithdrawDoesNot)
{
    // Without the link the offer is refused; the gateway offers it again at link-up.
    const auto gatewayd = StartedOrFail(TransportRole::kGatewayd, MakeTestConfig());
    ASSERT_NE(gatewayd, nullptr);

    ExpectError(gatewayd->SendAvailability(kFrontDoor, true), DdsGwError::PreconditionNotMet);
    EXPECT_TRUE(gatewayd->SendAvailability(kFrontDoor, false).has_value());
}

TEST(SocomTransportAvailability, IsRefusedAfterReleaseResources)
{
    const auto gatewayd = StartedOrFail(TransportRole::kGatewayd, MakeTestConfig());
    ASSERT_NE(gatewayd, nullptr);

    gatewayd->StopIngressAndDrain();
    gatewayd->ReleaseResources();

    ExpectError(gatewayd->SendAvailability(kFrontDoor, false), DdsGwError::PreconditionNotMet);
}

// -----------------------------------------------------------------------------------------------
// Offers and withdraws arrive at the peer, for its own service only.
// -----------------------------------------------------------------------------------------------

TEST(SocomTransportAvailability, OffersAndWithdrawsArriveFromGatewayd)
{
    HandlerCounts ddsd_counts;
    HandlerCounts gatewayd_counts;
    const auto pair = StartLinkedPair(MakeTestConfig(), ddsd_counts, gatewayd_counts);
    ASSERT_NE(pair.ddsd, nullptr);
    ASSERT_NE(pair.gatewayd, nullptr);

    ASSERT_TRUE(pair.gatewayd->SendAvailability(kFrontDoor, true).has_value());
    ASSERT_TRUE(pair.gatewayd->SendAvailability(kRearDoor, true).has_value());
    ASSERT_TRUE(WaitUntil(
        [&]() { return (ddsd_counts.CountOf(kFrontDoorKey, true) == 1) && (ddsd_counts.CountOf(kRearDoorKey, true) == 1); },
        kLinkTimeout));

    ASSERT_TRUE(pair.gatewayd->SendAvailability(kRearDoor, false).has_value());
    ASSERT_TRUE(WaitUntil([&]() { return ddsd_counts.CountOf(kRearDoorKey, false) == 1; }, kLinkTimeout));

    std::this_thread::sleep_for(kSettleTime);
    EXPECT_EQ(ddsd_counts.CountOf(kFrontDoorKey, false), 0);  // the other service stays offered
    EXPECT_EQ(gatewayd_counts.availability.load(), 0);        // gatewayd offers these, it does not receive them
}

TEST(SocomTransportAvailability, OffersAndWithdrawsArriveFromDdsd)
{
    HandlerCounts ddsd_counts;
    HandlerCounts gatewayd_counts;
    const auto pair = StartLinkedPair(MakeTestConfig(), ddsd_counts, gatewayd_counts);
    ASSERT_NE(pair.ddsd, nullptr);
    ASSERT_NE(pair.gatewayd, nullptr);

    ASSERT_TRUE(pair.ddsd->SendAvailability(kCamera, true).has_value());
    ASSERT_TRUE(WaitUntil([&]() { return gatewayd_counts.CountOf(kCameraKey, true) == 1; }, kLinkTimeout));

    ASSERT_TRUE(pair.ddsd->SendAvailability(kCamera, false).has_value());
    ASSERT_TRUE(WaitUntil([&]() { return gatewayd_counts.CountOf(kCameraKey, false) == 1; }, kLinkTimeout));
}

TEST(SocomTransportAvailability, RepeatingTheCurrentStateChangesNothing)
{
    // The early return: the same request twice is a success and reaches the peer once.
    HandlerCounts ddsd_counts;
    HandlerCounts gatewayd_counts;
    const auto pair = StartLinkedPair(MakeTestConfig(), ddsd_counts, gatewayd_counts);
    ASSERT_NE(pair.ddsd, nullptr);
    ASSERT_NE(pair.gatewayd, nullptr);

    ASSERT_TRUE(pair.gatewayd->SendAvailability(kFrontDoor, true).has_value());
    ASSERT_TRUE(pair.gatewayd->SendAvailability(kFrontDoor, true).has_value());
    ASSERT_TRUE(WaitUntil([&]() { return ddsd_counts.CountOf(kFrontDoorKey, true) == 1; }, kLinkTimeout));
    ASSERT_TRUE(pair.gatewayd->SendAvailability(kFrontDoor, false).has_value());
    ASSERT_TRUE(pair.gatewayd->SendAvailability(kFrontDoor, false).has_value());
    ASSERT_TRUE(WaitUntil([&]() { return ddsd_counts.CountOf(kFrontDoorKey, false) == 1; }, kLinkTimeout));

    std::this_thread::sleep_for(kSettleTime);
    EXPECT_EQ(ddsd_counts.CountOf(kFrontDoorKey, true), 1);
    EXPECT_EQ(ddsd_counts.CountOf(kFrontDoorKey, false), 1);
}

TEST(SocomTransportAvailability, WorksInsideTheLinkUpHandler)
{
    // The gateway offers its services again at link-up, from inside the link-up handler, which can
    // run even before its Start() has returned.
    const auto config = MakeTestConfig();
    HandlerCounts ddsd_counts;
    std::atomic<bool> offered{false};
    const auto ddsd = PreparedOrFail(TransportRole::kDdsd, config);
    const auto gatewayd = PreparedOrFail(TransportRole::kGatewayd, config);
    ASSERT_NE(ddsd, nullptr);
    ASSERT_NE(gatewayd, nullptr);
    RegisterCountingHandlers(*ddsd, ddsd_counts);
    RegisterNoOpHandlers(*gatewayd);
    SocomTransport* const transport = gatewayd.get();
    gatewayd->SetLinkUpHandler(
        [transport, &offered]() { offered.store(transport->SendAvailability(kFrontDoor, true).has_value()); });

    ASSERT_TRUE(ddsd->Start().has_value());
    ASSERT_TRUE(gatewayd->Start().has_value());

    ASSERT_TRUE(WaitUntil([&]() { return ddsd_counts.CountOf(kFrontDoorKey, true) == 1; }, kLinkTimeout));
    EXPECT_TRUE(offered.load());
}

TEST(SocomTransportAvailability, AWithdrawWorksAfterStopIngressAndDrain)
{
    // The gateway's orderly shutdown stops its ingress first, then withdraws its services.
    HandlerCounts ddsd_counts;
    HandlerCounts gatewayd_counts;
    const auto pair = StartLinkedPair(MakeTestConfig(), ddsd_counts, gatewayd_counts);
    ASSERT_NE(pair.ddsd, nullptr);
    ASSERT_NE(pair.gatewayd, nullptr);
    ASSERT_TRUE(pair.gatewayd->SendAvailability(kFrontDoor, true).has_value());
    ASSERT_TRUE(WaitUntil([&]() { return ddsd_counts.CountOf(kFrontDoorKey, true) == 1; }, kLinkTimeout));

    pair.gatewayd->StopIngressAndDrain();

    EXPECT_TRUE(pair.gatewayd->SendAvailability(kFrontDoor, false).has_value());
    EXPECT_TRUE(WaitUntil([&]() { return ddsd_counts.CountOf(kFrontDoorKey, false) == 1; }, kLinkTimeout));
}

// -----------------------------------------------------------------------------------------------
// The peer goes away and comes back.
// -----------------------------------------------------------------------------------------------

TEST(SocomTransportAvailability, GatewaydStopReportsEveryOfferedServiceUnavailableInDdsd)
{
    HandlerCounts ddsd_counts;
    HandlerCounts gatewayd_counts;
    auto pair = StartLinkedPair(MakeTestConfig(), ddsd_counts, gatewayd_counts);
    ASSERT_NE(pair.ddsd, nullptr);
    ASSERT_NE(pair.gatewayd, nullptr);
    ASSERT_TRUE(pair.gatewayd->SendAvailability(kFrontDoor, true).has_value());
    ASSERT_TRUE(pair.gatewayd->SendAvailability(kRearDoor, true).has_value());
    ASSERT_TRUE(WaitUntil(
        [&]() { return (ddsd_counts.CountOf(kFrontDoorKey, true) == 1) && (ddsd_counts.CountOf(kRearDoorKey, true) == 1); },
        kLinkTimeout));

    pair.gatewayd.reset();

    EXPECT_TRUE(WaitUntil(
        [&]() { return (ddsd_counts.CountOf(kFrontDoorKey, false) == 1) && (ddsd_counts.CountOf(kRearDoorKey, false) == 1); },
        kLinkTimeout));
    EXPECT_TRUE(WaitUntil([&]() { return ddsd_counts.link_down.load() == 1; }, kLinkTimeout));
}

TEST(SocomTransportAvailability, DdsdStopReportsItsOfferedServiceUnavailableInGatewayd)
{
    HandlerCounts ddsd_counts;
    HandlerCounts gatewayd_counts;
    auto pair = StartLinkedPair(MakeTestConfig(), ddsd_counts, gatewayd_counts);
    ASSERT_NE(pair.ddsd, nullptr);
    ASSERT_NE(pair.gatewayd, nullptr);
    ASSERT_TRUE(pair.ddsd->SendAvailability(kCamera, true).has_value());
    ASSERT_TRUE(WaitUntil([&]() { return gatewayd_counts.CountOf(kCameraKey, true) == 1; }, kLinkTimeout));

    pair.ddsd.reset();

    EXPECT_TRUE(WaitUntil([&]() { return gatewayd_counts.CountOf(kCameraKey, false) == 1; }, kLinkTimeout));
    EXPECT_TRUE(WaitUntil([&]() { return gatewayd_counts.link_down.load() == 1; }, kLinkTimeout));
}

TEST(SocomTransportAvailability, AfterADdsdRestartOfferedServicesReappearAndWithdrawnOnesDoNot)
{
    // gatewayd's offers stay in place while ddsd is away; the binding shows them to the new ddsd
    // without a new SendAvailability() call.
    const auto config = MakeTestConfig();
    HandlerCounts ddsd_counts;
    HandlerCounts second_ddsd_counts;
    HandlerCounts gatewayd_counts;
    auto pair = StartLinkedPair(config, ddsd_counts, gatewayd_counts);
    ASSERT_NE(pair.ddsd, nullptr);
    ASSERT_NE(pair.gatewayd, nullptr);
    ASSERT_TRUE(pair.gatewayd->SendAvailability(kFrontDoor, true).has_value());
    ASSERT_TRUE(pair.gatewayd->SendAvailability(kRearDoor, true).has_value());
    ASSERT_TRUE(pair.gatewayd->SendAvailability(kRearDoor, false).has_value());
    ASSERT_TRUE(WaitUntil([&]() { return ddsd_counts.CountOf(kFrontDoorKey, true) == 1; }, kLinkTimeout));

    pair.ddsd.reset();
    ASSERT_TRUE(WaitUntil([&]() { return gatewayd_counts.link_down.load() == 1; }, kLinkTimeout));
    pair.ddsd = PreparedOrFail(TransportRole::kDdsd, config);
    ASSERT_NE(pair.ddsd, nullptr);
    RegisterCountingHandlers(*pair.ddsd, second_ddsd_counts);
    ASSERT_TRUE(pair.ddsd->Start().has_value());

    ASSERT_TRUE(WaitUntil([&]() { return second_ddsd_counts.CountOf(kFrontDoorKey, true) == 1; }, kLinkTimeout));
    std::this_thread::sleep_for(kSettleTime);
    EXPECT_EQ(second_ddsd_counts.CountOf(kRearDoorKey, true), 0);
}

// -----------------------------------------------------------------------------------------------
// Data: the rules of Allocate().
// -----------------------------------------------------------------------------------------------

TEST(SocomTransportData, AllocateIsRefusedBeforeStart)
{
    const auto gatewayd = PreparedOrFail(TransportRole::kGatewayd, MakeTestConfig());
    ASSERT_NE(gatewayd, nullptr);

    ExpectError(gatewayd->Allocate(kFrontDoor, kDoorStatus), DdsGwError::PreconditionNotMet);
}

TEST(SocomTransportData, AllocateRejectsAWrongServiceOrEvent)
{
    const auto gatewayd = StartedOrFail(TransportRole::kGatewayd, MakeTestConfig());
    ASSERT_NE(gatewayd, nullptr);

    ExpectError(gatewayd->Allocate(kCamera + 1U, kImage), DdsGwError::BadParameter);    // no such service
    ExpectError(gatewayd->Allocate(kCamera, kImage), DdsGwError::BadParameter);         // gatewayd receives it
    ExpectError(gatewayd->Allocate(kRearDoor, kDoorConfig), DdsGwError::BadParameter);  // not rear_door's event
}

TEST(SocomTransportData, AllocateIsRefusedWhileTheServiceIsNotOffered)
{
    HandlerCounts ddsd_counts;
    HandlerCounts gatewayd_counts;
    const auto pair = StartLinkedPair(MakeTestConfig(), ddsd_counts, gatewayd_counts);
    ASSERT_NE(pair.gatewayd, nullptr);

    const auto sample = pair.gatewayd->Allocate(kFrontDoor, kDoorStatus);
    ExpectError(sample, DdsGwError::PreconditionNotMet);
    EXPECT_TRUE(FailedWith(sample, "not offered"));
}

TEST(SocomTransportData, AllocateSaysNotSubscribedUntilThePeerSubscribes)
{
    // ddsd's callback door is closed, so it never subscribes: the short gap after an offer, while
    // the peer's subscription is on its way, stays open for the test.
    HandlerCounts ddsd_counts;
    HandlerCounts gatewayd_counts;
    const auto pair = StartLinkedPair(MakeTestConfig(), ddsd_counts, gatewayd_counts);
    ASSERT_NE(pair.ddsd, nullptr);
    ASSERT_NE(pair.gatewayd, nullptr);
    pair.ddsd->StopIngressAndDrain();
    ASSERT_TRUE(pair.gatewayd->SendAvailability(kFrontDoor, true).has_value());
    std::this_thread::sleep_for(kSettleTime);

    const auto sample = pair.gatewayd->Allocate(kFrontDoor, kDoorStatus);
    ExpectError(sample, DdsGwError::PreconditionNotMet);
    EXPECT_TRUE(FailedWith(sample, "not subscribed"));
}

TEST(SocomTransportData, ASampleIsOneSlotOfItsService)
{
    HandlerCounts ddsd_counts;
    HandlerCounts gatewayd_counts;
    const auto pair = StartLinkedPair(MakeTestConfig(), ddsd_counts, gatewayd_counts);
    ASSERT_NE(pair.gatewayd, nullptr);
    ASSERT_TRUE(OfferAndWaitForSubscriber(*pair.gatewayd, kFrontDoor, kDoorStatus));
    ASSERT_TRUE(OfferAndWaitForSubscriber(*pair.gatewayd, kRearDoor, kDoorStatus));

    auto front = pair.gatewayd->Allocate(kFrontDoor, kDoorStatus);
    auto rear = pair.gatewayd->Allocate(kRearDoor, kDoorStatus);
    ASSERT_TRUE(front.has_value());
    ASSERT_TRUE(rear.has_value());
    EXPECT_EQ(front.value().wdata().size(), 96U);  // AlignUp(12 + 80, 8)
    EXPECT_EQ(rear.value().wdata().size(), 48U);   // AlignUp(12 + 32, 8)
}

TEST(SocomTransportData, AFullPoolRefusesAllocateUntilASlotIsFree)
{
    // front_door has 2 slots. A sample that the caller still holds keeps its slot.
    HandlerCounts ddsd_counts;
    HandlerCounts gatewayd_counts;
    const auto pair = StartLinkedPair(MakeTestConfig(), ddsd_counts, gatewayd_counts);
    ASSERT_NE(pair.gatewayd, nullptr);
    ASSERT_TRUE(OfferAndWaitForSubscriber(*pair.gatewayd, kFrontDoor, kDoorStatus));

    const auto second = pair.gatewayd->Allocate(kFrontDoor, kDoorStatus);
    ASSERT_TRUE(second.has_value());
    {
        const auto first = pair.gatewayd->Allocate(kFrontDoor, kDoorStatus);
        ASSERT_TRUE(first.has_value());
        const auto third = pair.gatewayd->Allocate(kFrontDoor, kDoorStatus);
        ASSERT_FALSE(third.has_value());
        EXPECT_FALSE(IsGatewayError(third.error(), DdsGwError::PreconditionNotMet));  // the pool's own error
    }  // `first` is destroyed here: its slot goes back to the pool

    EXPECT_TRUE(pair.gatewayd->Allocate(kFrontDoor, kDoorStatus).has_value());
}

// -----------------------------------------------------------------------------------------------
// Data: CDR arrives unchanged, with its service and event, in both directions.
// -----------------------------------------------------------------------------------------------

TEST(SocomTransportData, CdrArrivesUnchangedFromGatewaydToDdsd)
{
    HandlerCounts ddsd_counts;
    HandlerCounts gatewayd_counts;
    const auto pair = StartLinkedPair(MakeTestConfig(), ddsd_counts, gatewayd_counts);
    ASSERT_NE(pair.gatewayd, nullptr);
    ASSERT_TRUE(OfferAndWaitForSubscriber(*pair.gatewayd, kFrontDoor, kDoorConfig));

    const auto cdr = Pattern(kDoorConfigBytes);  // the event's full bound
    ASSERT_TRUE(SendCdr(*pair.gatewayd, kFrontDoor, kDoorConfig, cdr).has_value());

    ASSERT_TRUE(WaitUntil([&]() { return ddsd_counts.data.load() == 1; }, kLinkTimeout));
    const auto messages = ddsd_counts.Messages();
    EXPECT_EQ(messages[0].key, kFrontDoorKey);
    EXPECT_EQ(messages[0].event, kDoorConfig);
    EXPECT_EQ(messages[0].cdr, cdr);  // only the CDR: no header in front, nothing cut
}

TEST(SocomTransportData, CdrArrivesUnchangedFromDdsdToGatewayd)
{
    HandlerCounts ddsd_counts;
    HandlerCounts gatewayd_counts;
    const auto pair = StartLinkedPair(MakeTestConfig(), ddsd_counts, gatewayd_counts);
    ASSERT_NE(pair.ddsd, nullptr);
    ASSERT_TRUE(OfferAndWaitForSubscriber(*pair.ddsd, kCamera, kImage));

    const auto cdr = Pattern(kImageBytes);
    ASSERT_TRUE(SendCdr(*pair.ddsd, kCamera, kImage, cdr).has_value());

    ASSERT_TRUE(WaitUntil([&]() { return gatewayd_counts.data.load() == 1; }, kLinkTimeout));
    const auto messages = gatewayd_counts.Messages();
    EXPECT_EQ(messages[0].key, kCameraKey);
    EXPECT_EQ(messages[0].event, kImage);
    EXPECT_EQ(messages[0].cdr, cdr);
}

TEST(SocomTransportData, EventsOfOneServiceKeepTheirIdsSizesAndOrder)
{
    HandlerCounts ddsd_counts;
    HandlerCounts gatewayd_counts;
    const auto pair = StartLinkedPair(MakeTestConfig(), ddsd_counts, gatewayd_counts);
    ASSERT_NE(pair.gatewayd, nullptr);
    ASSERT_TRUE(OfferAndWaitForSubscriber(*pair.gatewayd, kFrontDoor, kDoorStatus));

    ASSERT_TRUE(SendCdr(*pair.gatewayd, kFrontDoor, kDoorStatus, Pattern(kDoorStatusBytes)).has_value());
    ASSERT_TRUE(SendCdr(*pair.gatewayd, kFrontDoor, kDoorConfig, Pattern(7U)).has_value());  // below its bound

    ASSERT_TRUE(WaitUntil([&]() { return ddsd_counts.data.load() == 2; }, kLinkTimeout));
    const auto messages = ddsd_counts.Messages();
    EXPECT_EQ(messages[0].event, kDoorStatus);
    EXPECT_EQ(messages[0].cdr, Pattern(kDoorStatusBytes));
    EXPECT_EQ(messages[1].event, kDoorConfig);
    EXPECT_EQ(messages[1].cdr, Pattern(7U));
}

// -----------------------------------------------------------------------------------------------
// Data: the checks of SendSample().
// -----------------------------------------------------------------------------------------------

TEST(SocomTransportData, SendSampleChecksTheEventsOwnBound)
{
    // front_door's slot holds 84 CDR bytes (for DoorConfig), but DoorStatus may use only 32.
    HandlerCounts ddsd_counts;
    HandlerCounts gatewayd_counts;
    const auto pair = StartLinkedPair(MakeTestConfig(), ddsd_counts, gatewayd_counts);
    ASSERT_NE(pair.gatewayd, nullptr);
    ASSERT_TRUE(OfferAndWaitForSubscriber(*pair.gatewayd, kFrontDoor, kDoorStatus));

    ExpectError(SendCdr(*pair.gatewayd, kFrontDoor, kDoorStatus, Pattern(kDoorStatusBytes + 1U)),
                DdsGwError::BadParameter);
    EXPECT_TRUE(SendCdr(*pair.gatewayd, kFrontDoor, kDoorStatus, Pattern(kDoorStatusBytes)).has_value());
}

TEST(SocomTransportData, SendSampleRejectsASampleOfAnotherService)
{
    HandlerCounts ddsd_counts;
    HandlerCounts gatewayd_counts;
    const auto pair = StartLinkedPair(MakeTestConfig(), ddsd_counts, gatewayd_counts);
    ASSERT_NE(pair.gatewayd, nullptr);
    ASSERT_TRUE(OfferAndWaitForSubscriber(*pair.gatewayd, kFrontDoor, kDoorStatus));
    ASSERT_TRUE(OfferAndWaitForSubscriber(*pair.gatewayd, kRearDoor, kDoorStatus));

    auto rear_sample = pair.gatewayd->Allocate(kRearDoor, kDoorStatus);
    ASSERT_TRUE(rear_sample.has_value());
    ExpectError(pair.gatewayd->SendSample(kFrontDoor, kDoorStatus, std::move(rear_sample).value(), 4U),
                DdsGwError::BadParameter);
}

TEST(SocomTransportData, ARefusedSampleGoesBackToThePool)
{
    // SendSample() consumes the sample even when it refuses it: front_door's 2 slots stay usable.
    HandlerCounts ddsd_counts;
    HandlerCounts gatewayd_counts;
    const auto pair = StartLinkedPair(MakeTestConfig(), ddsd_counts, gatewayd_counts);
    ASSERT_NE(pair.gatewayd, nullptr);
    ASSERT_TRUE(OfferAndWaitForSubscriber(*pair.gatewayd, kFrontDoor, kDoorStatus));

    for (int i = 0; i < 3; ++i)
    {
        ExpectError(SendCdr(*pair.gatewayd, kFrontDoor, kDoorStatus, Pattern(kDoorStatusBytes + 1U)),
                    DdsGwError::BadParameter);
    }
    const auto first = pair.gatewayd->Allocate(kFrontDoor, kDoorStatus);
    const auto second = pair.gatewayd->Allocate(kFrontDoor, kDoorStatus);
    EXPECT_TRUE(first.has_value());
    EXPECT_TRUE(second.has_value());
}

TEST(SocomTransportData, AWithdrawBetweenAllocateAndSendSampleIsRefused)
{
    HandlerCounts ddsd_counts;
    HandlerCounts gatewayd_counts;
    const auto pair = StartLinkedPair(MakeTestConfig(), ddsd_counts, gatewayd_counts);
    ASSERT_NE(pair.gatewayd, nullptr);
    ASSERT_TRUE(OfferAndWaitForSubscriber(*pair.gatewayd, kFrontDoor, kDoorStatus));

    auto sample = pair.gatewayd->Allocate(kFrontDoor, kDoorStatus);
    ASSERT_TRUE(sample.has_value());
    ASSERT_TRUE(pair.gatewayd->SendAvailability(kFrontDoor, false).has_value());
    const auto sent = pair.gatewayd->SendSample(kFrontDoor, kDoorStatus, std::move(sample).value(), 4U);
    ExpectError(sent, DdsGwError::PreconditionNotMet);
    EXPECT_TRUE(FailedWith(sent, "withdrawn"));
}

// DISABLED until the gateway IPC binding is fixed. When a provider withdraws a service, the
// binding removes the peers' connections but keeps their event subscriptions
// (binding_base.cpp, service_state_change). After a re-offer, the peer's new subscription is
// counted as a second one, so it is never forwarded to our server (service_state.hpp,
// update_event_subscription(): subscribes only when the set grows from 0 to 1). Data for the
// service then stops for good, without an error. A one-line fix in the binding
// (clear_event_subscriptions(key) when the local service becomes unavailable) makes this test
// pass; it was verified with --override_repository on 2026-11-10.
TEST(SocomTransportData, DISABLED_DataFlowsAgainAfterAWithdrawAndAReOffer)
{
    HandlerCounts ddsd_counts;
    HandlerCounts gatewayd_counts;
    const auto pair = StartLinkedPair(MakeTestConfig(), ddsd_counts, gatewayd_counts);
    ASSERT_NE(pair.gatewayd, nullptr);
    ASSERT_TRUE(OfferAndWaitForSubscriber(*pair.gatewayd, kFrontDoor, kDoorStatus));
    ASSERT_TRUE(pair.gatewayd->SendAvailability(kFrontDoor, false).has_value());

    ASSERT_TRUE(OfferAndWaitForSubscriber(*pair.gatewayd, kFrontDoor, kDoorStatus));
    ASSERT_TRUE(SendCdr(*pair.gatewayd, kFrontDoor, kDoorStatus, Pattern(5U)).has_value());
    EXPECT_TRUE(WaitUntil([&]() { return ddsd_counts.data.load() == 1; }, kLinkTimeout));
}

TEST(SocomTransportData, DataFlowsAgainAfterADdsdRestart)
{
    // SOCom drops a subscription when the service goes away: the new ddsd subscribes again.
    const auto config = MakeTestConfig();
    HandlerCounts ddsd_counts;
    HandlerCounts second_ddsd_counts;
    HandlerCounts gatewayd_counts;
    auto pair = StartLinkedPair(config, ddsd_counts, gatewayd_counts);
    ASSERT_NE(pair.gatewayd, nullptr);
    ASSERT_TRUE(OfferAndWaitForSubscriber(*pair.gatewayd, kFrontDoor, kDoorStatus));

    pair.ddsd.reset();
    ASSERT_TRUE(WaitUntil([&]() { return gatewayd_counts.link_down.load() == 1; }, kLinkTimeout));
    pair.ddsd = PreparedOrFail(TransportRole::kDdsd, config);
    ASSERT_NE(pair.ddsd, nullptr);
    RegisterCountingHandlers(*pair.ddsd, second_ddsd_counts);
    ASSERT_TRUE(pair.ddsd->Start().has_value());

    ASSERT_TRUE(WaitUntil([&]() { return pair.gatewayd->Allocate(kFrontDoor, kDoorStatus).has_value(); }, kLinkTimeout));
    ASSERT_TRUE(SendCdr(*pair.gatewayd, kFrontDoor, kDoorStatus, Pattern(9U)).has_value());
    ASSERT_TRUE(WaitUntil([&]() { return second_ddsd_counts.data.load() == 1; }, kLinkTimeout));
    EXPECT_EQ(second_ddsd_counts.Messages()[0].cdr, Pattern(9U));
}

// -----------------------------------------------------------------------------------------------
// Data: the receiver checks each message against its own configuration. (Here the two daemons
// are configured differently on purpose.)
// -----------------------------------------------------------------------------------------------

TEST(SocomTransportData, TheReceiverDropsAnEventItDoesNotKnow)
{
    auto ddsd_setup = MakeTestSetup();
    ddsd_setup.config.local_services[0].events.pop_back();  // ddsd's front_door has no DoorConfig
    const auto config = MakeTestConfig();
    HandlerCounts ddsd_counts;
    HandlerCounts gatewayd_counts;
    const auto ddsd = PreparedOrFail(TransportRole::kDdsd, config, ddsd_setup);
    const auto gatewayd = PreparedOrFail(TransportRole::kGatewayd, config);
    ASSERT_NE(ddsd, nullptr);
    ASSERT_NE(gatewayd, nullptr);
    RegisterCountingHandlers(*ddsd, ddsd_counts);
    RegisterCountingHandlers(*gatewayd, gatewayd_counts);
    ASSERT_TRUE(ddsd->Start().has_value());
    ASSERT_TRUE(gatewayd->Start().has_value());
    ASSERT_TRUE(WaitUntil([&]() { return gatewayd_counts.link_up.load() == 1; }, kLinkTimeout));
    ASSERT_TRUE(OfferAndWaitForSubscriber(*gatewayd, kFrontDoor, kDoorStatus));

    ASSERT_TRUE(SendCdr(*gatewayd, kFrontDoor, kDoorConfig, Pattern(8U)).has_value());  // dropped
    ASSERT_TRUE(SendCdr(*gatewayd, kFrontDoor, kDoorStatus, Pattern(4U)).has_value());  // delivered

    ASSERT_TRUE(WaitUntil([&]() { return ddsd_counts.data.load() == 1; }, kLinkTimeout));
    std::this_thread::sleep_for(kSettleTime);
    EXPECT_EQ(ddsd_counts.data.load(), 1);
    EXPECT_EQ(ddsd_counts.Messages()[0].event, kDoorStatus);
}

TEST(SocomTransportData, TheReceiverDropsACdrLargerThanItsBound)
{
    const auto ddsd_setup = MakeTestSetup(40U);  // ddsd's DoorConfig bound: 40 bytes, gatewayd's: 80
    const auto config = MakeTestConfig();
    HandlerCounts ddsd_counts;
    HandlerCounts gatewayd_counts;
    const auto ddsd = PreparedOrFail(TransportRole::kDdsd, config, ddsd_setup);
    const auto gatewayd = PreparedOrFail(TransportRole::kGatewayd, config);
    ASSERT_NE(ddsd, nullptr);
    ASSERT_NE(gatewayd, nullptr);
    RegisterCountingHandlers(*ddsd, ddsd_counts);
    RegisterCountingHandlers(*gatewayd, gatewayd_counts);
    ASSERT_TRUE(ddsd->Start().has_value());
    ASSERT_TRUE(gatewayd->Start().has_value());
    ASSERT_TRUE(WaitUntil([&]() { return gatewayd_counts.link_up.load() == 1; }, kLinkTimeout));
    ASSERT_TRUE(OfferAndWaitForSubscriber(*gatewayd, kFrontDoor, kDoorConfig));

    ASSERT_TRUE(SendCdr(*gatewayd, kFrontDoor, kDoorConfig, Pattern(41U)).has_value());  // dropped
    ASSERT_TRUE(SendCdr(*gatewayd, kFrontDoor, kDoorConfig, Pattern(40U)).has_value());  // delivered

    ASSERT_TRUE(WaitUntil([&]() { return ddsd_counts.data.load() == 1; }, kLinkTimeout));
    std::this_thread::sleep_for(kSettleTime);
    EXPECT_EQ(ddsd_counts.data.load(), 1);
    EXPECT_EQ(ddsd_counts.Messages()[0].cdr, Pattern(40U));
}

// -----------------------------------------------------------------------------------------------
// Data: the send functions refuse to run inside the data handler (no lock-order deadlock).
// -----------------------------------------------------------------------------------------------

TEST(SocomTransportData, SendCallsAreRefusedInsideTheDataHandler)
{
    const auto config = MakeTestConfig();
    HandlerCounts ddsd_counts;
    HandlerCounts gatewayd_counts;
    std::atomic<bool> handler_ran{false};
    std::atomic<bool> availability_refused{false};
    std::atomic<bool> allocate_refused{false};
    const auto ddsd = PreparedOrFail(TransportRole::kDdsd, config);
    const auto gatewayd = PreparedOrFail(TransportRole::kGatewayd, config);
    ASSERT_NE(ddsd, nullptr);
    ASSERT_NE(gatewayd, nullptr);
    RegisterCountingHandlers(*ddsd, ddsd_counts);
    RegisterCountingHandlers(*gatewayd, gatewayd_counts);
    SocomTransport* const transport = gatewayd.get();
    gatewayd->SetDataHandler([&, transport](service::ProviderId, service::ServiceKey, service::EventId, service::ByteView) {
        availability_refused.store(FailedWith(transport->SendAvailability(kFrontDoor, false), "data handler"));
        allocate_refused.store(FailedWith(transport->Allocate(kFrontDoor, kDoorStatus), "data handler"));
        handler_ran.store(true);
    });
    ASSERT_TRUE(ddsd->Start().has_value());
    ASSERT_TRUE(gatewayd->Start().has_value());
    ASSERT_TRUE(WaitUntil([&]() { return gatewayd_counts.link_up.load() == 1; }, kLinkTimeout));
    ASSERT_TRUE(OfferAndWaitForSubscriber(*ddsd, kCamera, kImage));

    ASSERT_TRUE(SendCdr(*ddsd, kCamera, kImage, Pattern(10U)).has_value());

    ASSERT_TRUE(WaitUntil([&]() { return handler_ran.load(); }, kLinkTimeout));
    EXPECT_TRUE(availability_refused.load());
    EXPECT_TRUE(allocate_refused.load());
    EXPECT_TRUE(gatewayd->SendAvailability(kFrontDoor, false).has_value());  // fine outside the handler
}

}  // namespace
}  // namespace dds_gateway::network::test
