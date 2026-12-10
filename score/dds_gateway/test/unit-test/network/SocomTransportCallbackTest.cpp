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
// Slice 2 (v2 interfaces): the handler rules and the link between the two daemons.
// Both roles run in this one test program (loopback). Data and availability arrive in slices 3
// and 4.

#include "score/dds_gateway/test/unit-test/network/SocomTransportTestUtils.h"

#include <gtest/gtest.h>
#include "score/gateway_ipc_binding/gateway_ipc_binding.hpp"

#include <atomic>
#include <cstddef>
#include <memory>
#include <thread>

namespace dds_gateway::network::test
{
namespace
{

using ::dds::DdsGwError;

// -----------------------------------------------------------------------------------------------
// Handler rules: all four before Start(), frozen at Start().
// -----------------------------------------------------------------------------------------------

TEST(SocomTransportHandlers, StartIsRefusedWhileAnyHandlerIsMissing)
{
    // A callback must never find "no handler": Start() refuses to open the door without all four.
    for (int missing = 0; missing < 4; ++missing)
    {
        SCOPED_TRACE(missing);
        const auto transport = PreparedOrFail(TransportRole::kDdsd, MakeTestConfig());
        ASSERT_NE(transport, nullptr);
        if (missing != 0)
        {
            transport->SetLinkUpHandler([]() {});
        }
        if (missing != 1)
        {
            transport->SetLinkDownHandler([]() {});
        }
        if (missing != 2)
        {
            transport->SetAvailabilityHandler([](service::ProviderId, service::ServiceKey, bool) {});
        }
        if (missing != 3)
        {
            transport->SetDataHandler(
                [](service::ProviderId, service::ServiceKey, service::EventId, service::ByteView) {});
        }

        const auto result = transport->Start();
        ASSERT_FALSE(result.has_value());
        EXPECT_TRUE(IsGatewayError(result.error(), DdsGwError::PreconditionNotMet));
    }
}

TEST(SocomTransportHandlers, StartSucceedsOnceTheMissingHandlersAreRegistered)
{
    // A missing handler is a mistake the owner can fix and retry. Unlike a failed activation, it
    // must not make the transport unusable.
    const auto transport = PreparedOrFail(TransportRole::kDdsd, MakeTestConfig());
    ASSERT_NE(transport, nullptr);
    ASSERT_FALSE(transport->Start().has_value());

    RegisterNoOpHandlers(*transport);
    EXPECT_TRUE(transport->Start().has_value());
}

TEST(SocomTransportHandlers, AHandlerRegisteredAfterStartIsIgnored)
{
    // Frozen at Start(): callbacks call the handlers without a copy and without a lock, which is
    // only safe if nobody can replace a handler while a callback uses it.
    const auto config = MakeTestConfig();
    HandlerCounts gatewayd_counts;
    std::atomic<int> late_link_up{0};
    const auto ddsd = PreparedOrFail(TransportRole::kDdsd, config);
    const auto gatewayd = PreparedOrFail(TransportRole::kGatewayd, config);
    ASSERT_NE(ddsd, nullptr);
    ASSERT_NE(gatewayd, nullptr);
    RegisterNoOpHandlers(*ddsd);
    RegisterCountingHandlers(*gatewayd, gatewayd_counts);

    ASSERT_TRUE(gatewayd->Start().has_value());
    gatewayd->SetLinkUpHandler([&late_link_up]() { late_link_up.fetch_add(1); });  // must be ignored

    ASSERT_TRUE(ddsd->Start().has_value());  // only now can the link come up
    ASSERT_TRUE(WaitUntil([&]() { return gatewayd_counts.link_up.load() == 1; }, kLinkTimeout));
    EXPECT_EQ(late_link_up.load(), 0);
}

// -----------------------------------------------------------------------------------------------
// Link up: the handshake (ddsd offers its control service, gatewayd answers) and readiness.
// -----------------------------------------------------------------------------------------------

TEST(SocomTransportLink, LinkUpArrivesExactlyOnceOnBothSides)
{
    HandlerCounts ddsd_counts;
    HandlerCounts gatewayd_counts;
    const auto pair = StartLinkedPair(MakeTestConfig(), ddsd_counts, gatewayd_counts);
    ASSERT_NE(pair.ddsd, nullptr);
    ASSERT_NE(pair.gatewayd, nullptr);

    std::this_thread::sleep_for(kSettleTime);  // room for a duplicate to show up
    EXPECT_EQ(gatewayd_counts.link_up.load(), 1);
    EXPECT_EQ(ddsd_counts.link_up.load(), 1);
    EXPECT_EQ(gatewayd_counts.link_down.load(), 0);
    EXPECT_EQ(ddsd_counts.link_down.load(), 0);
}

TEST(SocomTransportLink, BothSidesBecomeReadyAfterLinkUp)
{
    HandlerCounts ddsd_counts;
    HandlerCounts gatewayd_counts;
    const auto pair = StartLinkedPair(MakeTestConfig(), ddsd_counts, gatewayd_counts);
    ASSERT_NE(pair.ddsd, nullptr);
    ASSERT_NE(pair.gatewayd, nullptr);

    EXPECT_TRUE(pair.gatewayd->IsReady());
    EXPECT_TRUE(pair.ddsd->IsReady());
}

TEST(SocomTransportLink, AStartedTransportWithoutPeerIsNotReady)
{
    const auto gatewayd = PreparedOrFail(TransportRole::kGatewayd, MakeTestConfig());
    ASSERT_NE(gatewayd, nullptr);
    EXPECT_FALSE(gatewayd->IsReady());  // not started
    RegisterNoOpHandlers(*gatewayd);
    ASSERT_TRUE(gatewayd->Start().has_value());

    std::this_thread::sleep_for(kSettleTime);
    EXPECT_FALSE(gatewayd->IsReady());  // nobody to link to
}

TEST(SocomTransportLink, ComesUpWithTheMostServicesTheConnectMessageCarries)
{
    // gatewayd sends ddsd's whole shared-memory layout (2 control entries + one per service) in
    // ONE Connect message. With the largest layout the message still fits and the link comes up.
    constexpr std::size_t kServices = score::gateway_ipc_binding::kMax_find_service_elements - 2U;
    auto setup = MakeTestSetup();
    setup.config.local_services.clear();
    setup.config.remote_services.clear();
    for (std::size_t i = 0U; i < kServices; ++i)
    {
        setup.config.local_services.push_back(
            Service(static_cast<service::ServiceId>(100U + i), 1U, {Event(1U, "DoorStatus")}));
    }
    setup.capacity = MakeCapacity(setup.config);

    const auto config = MakeTestConfig();
    HandlerCounts ddsd_counts;
    HandlerCounts gatewayd_counts;
    const auto ddsd = PreparedOrFail(TransportRole::kDdsd, config, setup);
    const auto gatewayd = PreparedOrFail(TransportRole::kGatewayd, config, setup);
    ASSERT_NE(ddsd, nullptr);
    ASSERT_NE(gatewayd, nullptr);
    RegisterCountingHandlers(*ddsd, ddsd_counts);
    RegisterCountingHandlers(*gatewayd, gatewayd_counts);
    ASSERT_TRUE(ddsd->Start().has_value());
    ASSERT_TRUE(gatewayd->Start().has_value());

    EXPECT_TRUE(WaitUntil([&]() { return (ddsd_counts.link_up.load() == 1) && (gatewayd_counts.link_up.load() == 1); },
                          kLinkTimeout));
}

// -----------------------------------------------------------------------------------------------
// Link down and restart: the peer daemon goes away, and comes back.
// -----------------------------------------------------------------------------------------------

TEST(SocomTransportLink, DdsdStopGivesLinkDownInGatewayd)
{
    HandlerCounts ddsd_counts;
    HandlerCounts gatewayd_counts;
    auto pair = StartLinkedPair(MakeTestConfig(), ddsd_counts, gatewayd_counts);
    ASSERT_NE(pair.ddsd, nullptr);
    ASSERT_NE(pair.gatewayd, nullptr);

    pair.ddsd.reset();  // its socket closes; gatewayd's binding removes ddsd's control service

    ASSERT_TRUE(WaitUntil([&]() { return gatewayd_counts.link_down.load() == 1; }, kLinkTimeout));
    EXPECT_FALSE(pair.gatewayd->IsReady());
}

TEST(SocomTransportLink, GatewaydStopGivesLinkDownInDdsd)
{
    HandlerCounts ddsd_counts;
    HandlerCounts gatewayd_counts;
    auto pair = StartLinkedPair(MakeTestConfig(), ddsd_counts, gatewayd_counts);
    ASSERT_NE(pair.ddsd, nullptr);
    ASSERT_NE(pair.gatewayd, nullptr);

    pair.gatewayd.reset();

    ASSERT_TRUE(WaitUntil([&]() { return ddsd_counts.link_down.load() == 1; }, kLinkTimeout));
    EXPECT_FALSE(pair.ddsd->IsReady());
}

TEST(SocomTransportLink, DdsdRestartGivesLinkUpAgain)
{
    // gatewayd keeps running while ddsd stops and starts again with the same configuration.
    const auto config = MakeTestConfig();
    HandlerCounts ddsd_counts;
    HandlerCounts second_ddsd_counts;
    HandlerCounts gatewayd_counts;
    auto pair = StartLinkedPair(config, ddsd_counts, gatewayd_counts);
    ASSERT_NE(pair.ddsd, nullptr);
    ASSERT_NE(pair.gatewayd, nullptr);

    pair.ddsd.reset();
    ASSERT_TRUE(WaitUntil([&]() { return gatewayd_counts.link_down.load() == 1; }, kLinkTimeout));

    pair.ddsd = PreparedOrFail(TransportRole::kDdsd, config);  // same channel and names: a restart
    ASSERT_NE(pair.ddsd, nullptr);
    RegisterCountingHandlers(*pair.ddsd, second_ddsd_counts);
    ASSERT_TRUE(pair.ddsd->Start().has_value());

    ASSERT_TRUE(WaitUntil(
        [&]() { return (gatewayd_counts.link_up.load() == 2) && (second_ddsd_counts.link_up.load() == 1); },
        kLinkTimeout));
    EXPECT_TRUE(pair.gatewayd->IsReady());
    EXPECT_TRUE(pair.ddsd->IsReady());
    EXPECT_EQ(gatewayd_counts.link_down.load(), 1);
}

TEST(SocomTransportLink, GatewaydRestartGivesLinkUpAgain)
{
    // ddsd keeps running while gatewayd stops and starts again with the same configuration.
    const auto config = MakeTestConfig();
    HandlerCounts ddsd_counts;
    HandlerCounts gatewayd_counts;
    HandlerCounts second_gatewayd_counts;
    auto pair = StartLinkedPair(config, ddsd_counts, gatewayd_counts);
    ASSERT_NE(pair.ddsd, nullptr);
    ASSERT_NE(pair.gatewayd, nullptr);

    pair.gatewayd.reset();
    ASSERT_TRUE(WaitUntil([&]() { return ddsd_counts.link_down.load() == 1; }, kLinkTimeout));

    pair.gatewayd = PreparedOrFail(TransportRole::kGatewayd, config);
    ASSERT_NE(pair.gatewayd, nullptr);
    RegisterCountingHandlers(*pair.gatewayd, second_gatewayd_counts);
    ASSERT_TRUE(pair.gatewayd->Start().has_value());

    ASSERT_TRUE(WaitUntil(
        [&]() { return (ddsd_counts.link_up.load() == 2) && (second_gatewayd_counts.link_up.load() == 1); },
        kLinkTimeout));
    EXPECT_TRUE(pair.gatewayd->IsReady());
    EXPECT_TRUE(pair.ddsd->IsReady());
    EXPECT_EQ(ddsd_counts.link_down.load(), 1);
}

// -----------------------------------------------------------------------------------------------
// The callback door: after StopIngressAndDrain(), no handler runs any more.
// -----------------------------------------------------------------------------------------------

TEST(SocomTransportLink, NoLinkHandlerRunsAfterStopIngressAndDrain)
{
    HandlerCounts ddsd_counts;
    HandlerCounts gatewayd_counts;
    auto pair = StartLinkedPair(MakeTestConfig(), ddsd_counts, gatewayd_counts);
    ASSERT_NE(pair.ddsd, nullptr);
    ASSERT_NE(pair.gatewayd, nullptr);

    pair.gatewayd->StopIngressAndDrain();
    EXPECT_FALSE(pair.gatewayd->IsReady());

    pair.ddsd.reset();  // would give link down in gatewayd, but its door is closed
    std::this_thread::sleep_for(kSettleTime);
    EXPECT_EQ(gatewayd_counts.link_down.load(), 0);
}

}  // namespace
}  // namespace dds_gateway::network::test
