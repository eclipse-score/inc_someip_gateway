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
// Slice 2 (v2 interfaces): shutdown of the objects that slice 2 creates. StopIngressAndDrain(),
// ReleaseResources(), StopAndDrain() and the destructor. The send drain follows with slice 3.
// Slice 5: a shutdown step inside the transport's own callback stops the process (death tests).

#include "score/dds_gateway/test/unit-test/network/SocomTransportTestUtils.h"

#include <gtest/gtest.h>
#include <sys/resource.h>

#include <atomic>
#include <csignal>
#include <memory>
#include <thread>
#include <utility>

namespace dds_gateway::network::test
{
namespace
{

using ::dds::DdsGwError;

/// For the child process of a death test: a deliberate abort needs no core file (writing one
/// takes seconds and leaves a large file behind).
void DisableCoreDumps() noexcept
{
    const rlimit no_core_file{0U, 0U};
    (void)setrlimit(RLIMIT_CORE, &no_core_file);
}

std::unique_ptr<SocomTransport> CreatedOrFail(TransportRole role)
{
    auto created = SocomTransport::Create(role, MakeTestConfig());
    EXPECT_TRUE(created.has_value());
    return created.has_value() ? std::move(created).value() : nullptr;
}

/// A prepared and started ddsd without a peer.
std::unique_ptr<SocomTransport> StartedDdsdOrFail(const TransportConfig& config)
{
    auto transport = PreparedOrFail(TransportRole::kDdsd, config);
    if (transport == nullptr)
    {
        return nullptr;
    }
    RegisterNoOpHandlers(*transport);
    EXPECT_TRUE(transport->Start().has_value());
    return transport;
}

// -----------------------------------------------------------------------------------------------
// Every step is safe in every state, and more than once.
// -----------------------------------------------------------------------------------------------

TEST(SocomTransportShutdown, EachStepIsSafeOnAnUnpreparedTransport)
{
    const auto stopped = CreatedOrFail(TransportRole::kGatewayd);
    const auto released = CreatedOrFail(TransportRole::kGatewayd);
    const auto both = CreatedOrFail(TransportRole::kGatewayd);
    ASSERT_NE(stopped, nullptr);
    ASSERT_NE(released, nullptr);
    ASSERT_NE(both, nullptr);

    stopped->StopIngressAndDrain();
    released->ReleaseResources();
    both->StopAndDrain();
}

TEST(SocomTransportShutdown, IsSafeOnAPreparedTransportThatNeverStarted)
{
    const auto transport = PreparedOrFail(TransportRole::kGatewayd, MakeTestConfig());
    ASSERT_NE(transport, nullptr);

    transport->StopAndDrain();
}

TEST(SocomTransportShutdown, EveryStepIsSafeToRepeat)
{
    const auto transport = StartedDdsdOrFail(MakeTestConfig());
    ASSERT_NE(transport, nullptr);

    transport->StopIngressAndDrain();
    transport->StopIngressAndDrain();
    transport->ReleaseResources();
    transport->ReleaseResources();
    transport->StopAndDrain();
}

// -----------------------------------------------------------------------------------------------
// After shutdown: nothing restarts, and the OS resources are free again.
// -----------------------------------------------------------------------------------------------

TEST(SocomTransportShutdown, RefusesPrepareStartAndQueriesAfterShutdown)
{
    const auto setup = MakeTestSetup();
    const auto transport = StartedDdsdOrFail(MakeTestConfig());
    ASSERT_NE(transport, nullptr);

    transport->StopAndDrain();

    EXPECT_FALSE(transport->IsReady());

    const auto prepared = transport->PrepareStorage(setup.config, setup.types, setup.capacity);
    ASSERT_FALSE(prepared.has_value());
    EXPECT_TRUE(IsGatewayError(prepared.error(), DdsGwError::PreconditionNotMet));

    const auto started = transport->Start();
    ASSERT_FALSE(started.has_value());
    EXPECT_TRUE(IsGatewayError(started.error(), DdsGwError::PreconditionNotMet));

    const auto resolved = transport->ResolveService(kProvider, 5U, 1U, TransportDirection::kMwcomToDds);
    ASSERT_FALSE(resolved.has_value());
    EXPECT_TRUE(IsGatewayError(resolved.error(), DdsGwError::NotInitialized));
}

TEST(SocomTransportShutdown, ReleaseResourcesFreesTheChannel)
{
    // A second ddsd cannot listen on a channel that is in use (see SocomTransportStart). After
    // ReleaseResources() the socket is closed, so a new ddsd on the same channel starts.
    const auto config = MakeTestConfig();
    const auto first = StartedDdsdOrFail(config);
    ASSERT_NE(first, nullptr);

    first->StopIngressAndDrain();
    first->ReleaseResources();

    const auto second = StartedDdsdOrFail(config);
    EXPECT_NE(second, nullptr);
}

// -----------------------------------------------------------------------------------------------
// A linked pair: the peer sees the shutdown as link down.
// -----------------------------------------------------------------------------------------------

TEST(SocomTransportShutdown, ReleasingOneSideGivesLinkDownOnTheOther)
{
    HandlerCounts ddsd_counts;
    HandlerCounts gatewayd_counts;
    auto pair = StartLinkedPair(MakeTestConfig(), ddsd_counts, gatewayd_counts);
    ASSERT_NE(pair.ddsd, nullptr);
    ASSERT_NE(pair.gatewayd, nullptr);

    pair.gatewayd->StopIngressAndDrain();
    pair.gatewayd->ReleaseResources();

    EXPECT_TRUE(WaitUntil([&]() { return ddsd_counts.link_down.load() == 1; }, kLinkTimeout));
    EXPECT_EQ(gatewayd_counts.link_down.load(), 0);  // its own door was closed first
}

// -----------------------------------------------------------------------------------------------
// Slice 5: a shutdown step called from inside the transport's own callback would wait for itself
// forever. The process stops with a message instead. (Death tests: the code runs in a child
// process; "threadsafe" starts the child fresh, so no running thread is copied into it.)
// -----------------------------------------------------------------------------------------------

TEST(SocomTransportShutdownDeathTest, StopAndDrainInsideItsOwnLinkDownHandlerStopsTheProcess)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    EXPECT_EXIT(
        {
            DisableCoreDumps();
            const auto config = MakeTestConfig();
            std::atomic<int> link_up{0};
            auto ddsd = PreparedOrFail(TransportRole::kDdsd, config);
            const auto gatewayd = PreparedOrFail(TransportRole::kGatewayd, config);
            SocomTransport* const transport = gatewayd.get();
            RegisterNoOpHandlers(*ddsd);
            RegisterNoOpHandlers(*gatewayd);
            gatewayd->SetLinkUpHandler([&link_up]() { link_up.fetch_add(1); });
            gatewayd->SetLinkDownHandler([transport]() { transport->StopAndDrain(); });  // the mistake
            (void)ddsd->Start();
            (void)gatewayd->Start();
            (void)WaitUntil([&]() { return link_up.load() == 1; }, kLinkTimeout);

            ddsd.reset();  // gatewayd's link-down handler runs, and calls StopAndDrain() on itself
            std::this_thread::sleep_for(kLinkTimeout);  // not reached: the process stops first
        },
        testing::KilledBySignal(SIGABRT),
        "");
}

TEST(SocomTransportShutdownDeathTest, DestroyingTheTransportInsideItsOwnHandlerStopsTheProcess)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    EXPECT_EXIT(
        {
            DisableCoreDumps();
            const auto config = MakeTestConfig();
            HandlerCounts ddsd_counts;
            std::atomic<int> gatewayd_link_up{0};
            std::unique_ptr<SocomTransport> gatewayd;
            const auto ddsd = PreparedOrFail(TransportRole::kDdsd, config);
            gatewayd = PreparedOrFail(TransportRole::kGatewayd, config);
            RegisterCountingHandlers(*ddsd, ddsd_counts);
            RegisterNoOpHandlers(*gatewayd);
            gatewayd->SetLinkUpHandler([&gatewayd_link_up]() { gatewayd_link_up.fetch_add(1); });
            gatewayd->SetAvailabilityHandler(
                [&gatewayd](service::ProviderId, service::ServiceKey, bool) { gatewayd.reset(); });  // the mistake
            (void)ddsd->Start();
            (void)gatewayd->Start();
            (void)WaitUntil([&]() { return (gatewayd_link_up.load() == 1) && (ddsd_counts.link_up.load() == 1); },
                            kLinkTimeout);

            (void)ddsd->SendAvailability(kCamera, true);  // gatewayd's availability handler runs
            std::this_thread::sleep_for(kLinkTimeout);     // not reached: the process stops first
        },
        testing::KilledBySignal(SIGABRT),
        "");
}

}  // namespace
}  // namespace dds_gateway::network::test
