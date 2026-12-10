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
// Slice 1 (v2 interfaces): Create() validates the TransportConfig, PrepareStorage() builds the
// resource table, ResolveService() and MaxPayloadBytes() read it.
// Slice 2: Start() activates what PrepareStorage() created, and never waits for the peer.

#include "score/dds_gateway/test/unit-test/network/SocomTransportTestUtils.h"

#include <gtest/gtest.h>
#include "score/gateway_ipc_binding/gateway_ipc_binding.hpp"

#include <sys/un.h>

#include <chrono>
#include <cstddef>
#include <memory>
#include <string>
#include <utility>

namespace dds_gateway::network::test
{
namespace
{

using ::dds::DdsGwError;

std::unique_ptr<SocomTransport> MakeTransport(TransportRole role, const TransportConfig& config)
{
    auto transport = SocomTransport::Create(role, config);
    EXPECT_TRUE(transport.has_value());
    return transport.has_value() ? std::move(transport).value() : nullptr;
}

std::unique_ptr<SocomTransport> MakeTransport(TransportRole role)
{
    return MakeTransport(role, MakeTestConfig());
}

/// Creates and prepares a transport; fails the test if either step fails.
std::unique_ptr<SocomTransport> MakePreparedTransport(TransportRole role, const TestSetup& setup)
{
    auto transport = MakeTransport(role);
    if (transport == nullptr)
    {
        return nullptr;
    }
    const auto prepared = transport->PrepareStorage(setup.config, setup.types, setup.capacity);
    EXPECT_TRUE(prepared.has_value());
    return transport;
}

/// The error code PrepareStorage() returns for `setup`, with a fresh gatewayd transport.
score::Result<void> Prepare(const TestSetup& setup, const TransportConfig& config = MakeTestConfig())
{
    auto transport = MakeTransport(TransportRole::kGatewayd, config);
    if (transport == nullptr)
    {
        return score::MakeUnexpected(DdsGwError::Error);
    }
    return transport->PrepareStorage(setup.config, setup.types, setup.capacity);
}

// -----------------------------------------------------------------------------------------------
// Create(): the TransportConfig is checked once, before any OS resource exists.
// -----------------------------------------------------------------------------------------------

TEST(SocomTransportCreate, AcceptsTheDefaultLimits)
{
    EXPECT_TRUE(SocomTransport::Create(TransportRole::kGatewayd, MakeTestConfig()).has_value());
    EXPECT_TRUE(SocomTransport::Create(TransportRole::kDdsd, MakeTestConfig()).has_value());
}

TEST(SocomTransportCreate, RejectsAnEmptyChannelName)
{
    auto config = MakeTestConfig();
    config.channel_name.clear();

    const auto transport = SocomTransport::Create(TransportRole::kGatewayd, config);
    ASSERT_FALSE(transport.has_value());
    EXPECT_TRUE(IsGatewayError(transport.error(), DdsGwError::BadParameter));
}

// message_passing cuts an abstract socket name to sizeof(sun_path) - 2 bytes. Two longer names
// that differ only after that point would silently become the same socket.
TEST(SocomTransportCreate, RejectsAChannelNameThatMessagePassingWouldCut)
{
    auto config = MakeTestConfig();
    config.channel_name = std::string(sizeof(sockaddr_un::sun_path) - 1U, 'c');

    const auto transport = SocomTransport::Create(TransportRole::kGatewayd, config);
    ASSERT_FALSE(transport.has_value());
    EXPECT_TRUE(IsGatewayError(transport.error(), DdsGwError::BadParameter));
}

TEST(SocomTransportCreate, AcceptsTheLongestChannelName)
{
    auto config = MakeTestConfig();
    config.channel_name = std::string(sizeof(sockaddr_un::sun_path) - 2U, 'c');

    EXPECT_TRUE(SocomTransport::Create(TransportRole::kGatewayd, config).has_value());
}

// The channel name is part of every shared-memory name, and a POSIX shared-memory name may
// contain only its leading '/'.
TEST(SocomTransportCreate, RejectsASlashInTheChannelName)
{
    auto config = MakeTestConfig();
    config.channel_name = "dds/gw";

    const auto transport = SocomTransport::Create(TransportRole::kGatewayd, config);
    ASSERT_FALSE(transport.has_value());
    EXPECT_TRUE(IsGatewayError(transport.error(), DdsGwError::BadParameter));
}

// message_passing refuses messages longer than max_ipc_message_bytes, and the binding ignores
// that error: with a smaller limit, gatewayd's Connect message would never arrive.
TEST(SocomTransportCreate, RejectsAnIpcMessageLimitBelowTheBindingsConnectMessage)
{
    auto config = MakeTestConfig();
    config.max_ipc_message_bytes = 100U;

    const auto transport = SocomTransport::Create(TransportRole::kGatewayd, config);
    ASSERT_FALSE(transport.has_value());
    EXPECT_TRUE(IsGatewayError(transport.error(), DdsGwError::BadParameter));
}

TEST(SocomTransportCreate, RejectsZeroMinimumSlots)
{
    auto config = MakeTestConfig();
    config.min_slots_per_service = 0U;

    const auto transport = SocomTransport::Create(TransportRole::kGatewayd, config);
    ASSERT_FALSE(transport.has_value());
    EXPECT_TRUE(IsGatewayError(transport.error(), DdsGwError::BadParameter));
}

TEST(SocomTransportCreate, RejectsAMinimumAboveTheMaximum)
{
    auto config = MakeTestConfig();
    config.min_slots_per_service = 5U;
    config.max_slots_per_service = 4U;

    const auto transport = SocomTransport::Create(TransportRole::kGatewayd, config);
    ASSERT_FALSE(transport.has_value());
    EXPECT_TRUE(IsGatewayError(transport.error(), DdsGwError::BadParameter));
}

// -----------------------------------------------------------------------------------------------
// PrepareStorage(): one resource per configured service, sized from its own datatypes.
// -----------------------------------------------------------------------------------------------

TEST(SocomTransportPrepare, SizesEachServiceFromItsOwnLargestEvent)
{
    const auto setup = MakeTestSetup();
    const auto transport = MakePreparedTransport(TransportRole::kGatewayd, setup);
    ASSERT_NE(transport, nullptr);

    const auto front = transport->MaxPayloadBytes(kFrontDoor);
    const auto rear = transport->MaxPayloadBytes(kRearDoor);
    ASSERT_TRUE(front.has_value());
    ASSERT_TRUE(rear.has_value());
    EXPECT_EQ(front.value(), kDoorConfigBytes);  // the larger of its two events
    EXPECT_EQ(rear.value(), kDoorStatusBytes);   // not inflated by front_door's larger event
}

TEST(SocomTransportPrepare, IndexesServicesInConfigurationOrderLocalFirst)
{
    const auto setup = MakeTestSetup();
    const auto transport = MakePreparedTransport(TransportRole::kGatewayd, setup);
    ASSERT_NE(transport, nullptr);

    const auto front = transport->ResolveService(kProvider, 5U, 1U, TransportDirection::kMwcomToDds);
    const auto rear = transport->ResolveService(kProvider, 5U, 2U, TransportDirection::kMwcomToDds);
    const auto camera = transport->ResolveService(kProvider, 6U, 1U, TransportDirection::kDdsToMwcom);
    ASSERT_TRUE(front.has_value());
    ASSERT_TRUE(rear.has_value());
    ASSERT_TRUE(camera.has_value());
    EXPECT_EQ(front.value(), kFrontDoor);
    EXPECT_EQ(rear.value(), kRearDoor);
    EXPECT_EQ(camera.value(), kCamera);
}

TEST(SocomTransportPrepare, ResolveServiceMatchesTheDirection)
{
    const auto setup = MakeTestSetup();
    const auto transport = MakePreparedTransport(TransportRole::kGatewayd, setup);
    ASSERT_NE(transport, nullptr);

    const auto front = transport->ResolveService(kProvider, 5U, 1U, TransportDirection::kDdsToMwcom);
    const auto camera = transport->ResolveService(kProvider, 6U, 1U, TransportDirection::kMwcomToDds);
    ASSERT_FALSE(front.has_value());
    ASSERT_FALSE(camera.has_value());
    EXPECT_TRUE(IsGatewayError(front.error(), DdsGwError::BadParameter));
    EXPECT_TRUE(IsGatewayError(camera.error(), DdsGwError::BadParameter));
}

TEST(SocomTransportPrepare, ResolveServiceRejectsAnUnknownService)
{
    const auto setup = MakeTestSetup();
    const auto transport = MakePreparedTransport(TransportRole::kGatewayd, setup);
    ASSERT_NE(transport, nullptr);

    const auto unknown = transport->ResolveService(kProvider, 99U, 1U, TransportDirection::kMwcomToDds);
    ASSERT_FALSE(unknown.has_value());
    EXPECT_TRUE(IsGatewayError(unknown.error(), DdsGwError::BadParameter));
}

// Interim rule (2026-10-12): today's ddsd builds the keys of both directions with gatewayd's
// provider id, so a remote service's key carries the local provider id, not the remote one.
TEST(SocomTransportPrepare, RemoteServiceKeysUseTheLocalProviderId)
{
    auto setup = MakeTestSetup();
    setup.config.remote_services[0].expected_provider_id = 9U;
    const auto transport = MakePreparedTransport(TransportRole::kGatewayd, setup);
    ASSERT_NE(transport, nullptr);

    EXPECT_TRUE(transport->ResolveService(kProvider, 6U, 1U, TransportDirection::kDdsToMwcom).has_value());
    EXPECT_FALSE(transport->ResolveService(9U, 6U, 1U, TransportDirection::kDdsToMwcom).has_value());
}

TEST(SocomTransportPrepare, MaxPayloadBytesOnlyForServicesThisDaemonSends)
{
    const auto setup = MakeTestSetup();
    const auto gatewayd = MakePreparedTransport(TransportRole::kGatewayd, setup);
    const auto ddsd = MakePreparedTransport(TransportRole::kDdsd, setup);
    ASSERT_NE(gatewayd, nullptr);
    ASSERT_NE(ddsd, nullptr);

    // gatewayd sends mw::com -> DDS, ddsd sends DDS -> mw::com.
    const auto gatewayd_camera = gatewayd->MaxPayloadBytes(kCamera);
    ASSERT_FALSE(gatewayd_camera.has_value());
    EXPECT_TRUE(IsGatewayError(gatewayd_camera.error(), DdsGwError::BadParameter));

    const auto ddsd_camera = ddsd->MaxPayloadBytes(kCamera);
    ASSERT_TRUE(ddsd_camera.has_value());
    EXPECT_EQ(ddsd_camera.value(), kImageBytes);

    const auto ddsd_front = ddsd->MaxPayloadBytes(kFrontDoor);
    ASSERT_FALSE(ddsd_front.has_value());
    EXPECT_TRUE(IsGatewayError(ddsd_front.error(), DdsGwError::BadParameter));
}

TEST(SocomTransportPrepare, MaxPayloadBytesRejectsAnInvalidIndex)
{
    const auto setup = MakeTestSetup();
    const auto transport = MakePreparedTransport(TransportRole::kGatewayd, setup);
    ASSERT_NE(transport, nullptr);

    const auto past_end = transport->MaxPayloadBytes(3U);
    const auto invalid = transport->MaxPayloadBytes(kInvalidServiceIndex);
    ASSERT_FALSE(past_end.has_value());
    ASSERT_FALSE(invalid.has_value());
    EXPECT_TRUE(IsGatewayError(past_end.error(), DdsGwError::BadParameter));
    EXPECT_TRUE(IsGatewayError(invalid.error(), DdsGwError::BadParameter));
}

TEST(SocomTransportPrepare, QueriesBeforePrepareStorageFail)
{
    const auto transport = MakeTransport(TransportRole::kGatewayd);
    ASSERT_NE(transport, nullptr);

    const auto resolved = transport->ResolveService(kProvider, 5U, 1U, TransportDirection::kMwcomToDds);
    const auto max_payload = transport->MaxPayloadBytes(kFrontDoor);
    ASSERT_FALSE(resolved.has_value());
    ASSERT_FALSE(max_payload.has_value());
    EXPECT_TRUE(IsGatewayError(resolved.error(), DdsGwError::NotInitialized));
    EXPECT_TRUE(IsGatewayError(max_payload.error(), DdsGwError::NotInitialized));
}

// -----------------------------------------------------------------------------------------------
// PrepareStorage(): a configuration that cannot work is refused at startup, with a clear error.
// -----------------------------------------------------------------------------------------------

TEST(SocomTransportPrepare, RejectsAnUnknownDatatype)
{
    auto setup = MakeTestSetup();
    setup.config.local_services[1].events[0].data_type_id = "NotRegistered";

    const auto result = Prepare(setup);
    ASSERT_FALSE(result.has_value());
    EXPECT_TRUE(IsGatewayError(result.error(), DdsGwError::DynamicTypeNotFound));
}

TEST(SocomTransportPrepare, RejectsADatatypeWithoutABoundForItsRepresentation)
{
    auto setup = MakeTestSetup();
    dds::TypeSizeBounds bounds{};  // supports_xcdr1 == false
    ASSERT_TRUE(setup.types
                    .Add(std::make_unique<dds::DynamicType>("NoBound", "NoBound", "NoBound",
                                                            dds::DataRepresentation::kXcdr1, 1U,
                                                            std::vector<dds::DynamicMember>{}, bounds))
                    .has_value());
    setup.config.local_services[1].events[0].data_type_id = "NoBound";

    const auto result = Prepare(setup);
    ASSERT_FALSE(result.has_value());
    EXPECT_TRUE(IsGatewayError(result.error(), DdsGwError::BadParameter));
}

TEST(SocomTransportPrepare, RejectsAServiceWithoutEvents)
{
    auto setup = MakeTestSetup();
    setup.config.local_services[1].events.clear();

    const auto result = Prepare(setup);
    ASSERT_FALSE(result.has_value());
    EXPECT_TRUE(IsGatewayError(result.error(), DdsGwError::BadParameter));
}

TEST(SocomTransportPrepare, RejectsADuplicateEventId)
{
    auto setup = MakeTestSetup();
    setup.config.local_services[0].events[1].event_id = setup.config.local_services[0].events[0].event_id;

    const auto result = Prepare(setup);
    ASSERT_FALSE(result.has_value());
    EXPECT_TRUE(IsGatewayError(result.error(), DdsGwError::DuplicateEventId));
}

TEST(SocomTransportPrepare, RejectsADuplicateService)
{
    auto setup = MakeTestSetup();
    setup.config.local_services.push_back(setup.config.local_services[0]);
    setup.capacity = MakeCapacity(setup.config);

    const auto result = Prepare(setup);
    ASSERT_FALSE(result.has_value());
    EXPECT_TRUE(IsGatewayError(result.error(), DdsGwError::DuplicateServiceConfiguration));
}

// Both directions would derive the same shared-memory names for the same key.
TEST(SocomTransportPrepare, RejectsTheSameServiceInBothDirections)
{
    auto setup = MakeTestSetup();
    setup.config.remote_services.push_back(setup.config.local_services[0]);
    setup.capacity = MakeCapacity(setup.config);

    const auto result = Prepare(setup);
    ASSERT_FALSE(result.has_value());
    EXPECT_TRUE(IsGatewayError(result.error(), DdsGwError::DuplicateServiceConfiguration));
}

// No connector is ever created after PrepareStorage(), so the capacity must cover them all.
TEST(SocomTransportPrepare, RejectsACapacityThatDoesNotMatchTheConfiguration)
{
    auto setup = MakeTestSetup();
    setup.capacity.local_services = 1U;

    const auto result = Prepare(setup);
    ASSERT_FALSE(result.has_value());
    EXPECT_TRUE(IsGatewayError(result.error(), DdsGwError::ConfigurationMismatch));
}

TEST(SocomTransportPrepare, RejectsAnEventLargerThanTheIpcMessageLimit)
{
    auto setup = MakeTestSetup();
    AddType(setup.types, "Huge", 40000U);  // header + CDR > the default 32768-byte limit
    setup.config.remote_services[0].events[0].data_type_id = "Huge";

    const auto result = Prepare(setup);
    ASSERT_FALSE(result.has_value());
    EXPECT_TRUE(IsGatewayError(result.error(), DdsGwError::BadParameter));
}

// gatewayd sends ddsd's whole shared-memory layout in one Connect message, which has room for a
// fixed number of entries: two of them are the control link, the rest one per service.
TEST(SocomTransportPrepare, RejectsMoreServicesThanTheConnectMessageCarries)
{
    constexpr std::size_t kServiceEntries = score::gateway_ipc_binding::kMax_find_service_elements - 2U;
    auto setup = MakeTestSetup();
    setup.config.local_services.clear();
    setup.config.remote_services.clear();
    for (std::size_t i = 0U; i < kServiceEntries; ++i)
    {
        setup.config.local_services.push_back(
            Service(static_cast<service::ServiceId>(100U + i), 1U, {Event(1U, "DoorStatus")}));
    }
    setup.capacity = MakeCapacity(setup.config);
    EXPECT_TRUE(Prepare(setup).has_value());  // exactly full

    setup.config.local_services.push_back(Service(500U, 1U, {Event(1U, "DoorStatus")}));
    setup.capacity = MakeCapacity(setup.config);
    const auto result = Prepare(setup);
    ASSERT_FALSE(result.has_value());
    EXPECT_TRUE(IsGatewayError(result.error(), DdsGwError::OutOfResources));
}

// The budget counts only the shared memory that this daemon creates: the real pool of every
// service it sends, a 1-byte region for every service it receives, and its two 1-byte control
// regions. The exact numbers check the slot formula (alignment, slot count from the queue depth,
// minimum slots) end to end.
TEST(SocomTransportPrepare, SharedMemoryBudgetCountsOwnRegionsExactly)
{
    const auto setup = MakeTestSetup();

    auto config = MakeTestConfig();
    config.max_total_shm_bytes = kGatewaydShmBytes;
    EXPECT_TRUE(Prepare(setup, config).has_value());

    config = MakeTestConfig();
    config.max_total_shm_bytes = kGatewaydShmBytes - 1U;
    const auto too_small = Prepare(setup, config);
    ASSERT_FALSE(too_small.has_value());
    EXPECT_TRUE(IsGatewayError(too_small.error(), DdsGwError::OutOfResources));
}

TEST(SocomTransportPrepare, SharedMemoryBudgetIsPerRole)
{
    const auto setup = MakeTestSetup();

    auto config = MakeTestConfig();
    config.max_total_shm_bytes = kDdsdShmBytes;
    auto ddsd = MakeTransport(TransportRole::kDdsd, config);
    ASSERT_NE(ddsd, nullptr);
    EXPECT_TRUE(ddsd->PrepareStorage(setup.config, setup.types, setup.capacity).has_value());

    config = MakeTestConfig();
    config.max_total_shm_bytes = kDdsdShmBytes - 1U;
    auto ddsd_too_small = MakeTransport(TransportRole::kDdsd, config);
    ASSERT_NE(ddsd_too_small, nullptr);
    const auto result = ddsd_too_small->PrepareStorage(setup.config, setup.types, setup.capacity);
    ASSERT_FALSE(result.has_value());
    EXPECT_TRUE(IsGatewayError(result.error(), DdsGwError::OutOfResources));
}

TEST(SocomTransportPrepare, SlotCountIsClampedToTheMaximum)
{
    const auto setup = MakeTestSetup();

    // rear_door asks for 4 slots (queue depth 4); with at most 3, it gets 3 x 48 B.
    constexpr std::size_t kClampedShmBytes = (2U * 96U) + (3U * 48U) + 1U + kControlShmBytes;
    auto config = MakeTestConfig();
    config.max_slots_per_service = 3U;
    config.max_total_shm_bytes = kClampedShmBytes;
    EXPECT_TRUE(Prepare(setup, config).has_value());

    config = MakeTestConfig();
    config.max_slots_per_service = 3U;
    config.max_total_shm_bytes = kClampedShmBytes - 1U;
    EXPECT_FALSE(Prepare(setup, config).has_value());
}

TEST(SocomTransportPrepare, RejectsASecondCall)
{
    const auto setup = MakeTestSetup();
    const auto transport = MakePreparedTransport(TransportRole::kGatewayd, setup);
    ASSERT_NE(transport, nullptr);

    const auto second = transport->PrepareStorage(setup.config, setup.types, setup.capacity);
    ASSERT_FALSE(second.has_value());
    EXPECT_TRUE(IsGatewayError(second.error(), DdsGwError::AlreadyInitialized));
}

TEST(SocomTransportPrepare, AFailedCallLeavesNothingBehind)
{
    auto bad = MakeTestSetup();
    bad.config.remote_services[0].events[0].data_type_id = "NotRegistered";  // the last service fails
    const auto good = MakeTestSetup();

    const auto transport = MakeTransport(TransportRole::kGatewayd);
    ASSERT_NE(transport, nullptr);
    ASSERT_FALSE(transport->PrepareStorage(bad.config, bad.types, bad.capacity).has_value());

    // The first two services were already in the table when the third one failed: they are gone.
    const auto resolved = transport->ResolveService(kProvider, 5U, 1U, TransportDirection::kMwcomToDds);
    ASSERT_FALSE(resolved.has_value());
    EXPECT_TRUE(IsGatewayError(resolved.error(), DdsGwError::NotInitialized));

    // A corrected configuration can be prepared afterwards.
    EXPECT_TRUE(transport->PrepareStorage(good.config, good.types, good.capacity).has_value());
    EXPECT_TRUE(transport->ResolveService(kProvider, 5U, 1U, TransportDirection::kMwcomToDds).has_value());
}

// -----------------------------------------------------------------------------------------------
// Start(): only after PrepareStorage(), only once, and it never waits for the peer daemon.
// -----------------------------------------------------------------------------------------------

TEST(SocomTransportStart, IsRefusedBeforePrepareStorage)
{
    const auto transport = MakeTransport(TransportRole::kGatewayd);
    ASSERT_NE(transport, nullptr);
    RegisterNoOpHandlers(*transport);

    const auto result = transport->Start();
    ASSERT_FALSE(result.has_value());
    EXPECT_TRUE(IsGatewayError(result.error(), DdsGwError::NotInitialized));
}

TEST(SocomTransportStart, IsRefusedTheSecondTime)
{
    const auto transport = PreparedOrFail(TransportRole::kDdsd, MakeTestConfig());
    ASSERT_NE(transport, nullptr);
    RegisterNoOpHandlers(*transport);
    ASSERT_TRUE(transport->Start().has_value());

    const auto second = transport->Start();
    ASSERT_FALSE(second.has_value());
    EXPECT_TRUE(IsGatewayError(second.error(), DdsGwError::AlreadyInitialized));
}

TEST(SocomTransportStart, IsRefusedAfterAFailedStart)
{
    // A second ddsd on the same channel cannot listen, so its Start() really fails. Its resources
    // were already handed to the binding: a retry must be refused, not attempted.
    const auto config = MakeTestConfig();
    const auto first = PreparedOrFail(TransportRole::kDdsd, config);
    const auto second = PreparedOrFail(TransportRole::kDdsd, config);
    ASSERT_NE(first, nullptr);
    ASSERT_NE(second, nullptr);
    RegisterNoOpHandlers(*first);
    RegisterNoOpHandlers(*second);
    ASSERT_TRUE(first->Start().has_value());

    // The socket name is taken: the binding's own error, not one of Start()'s rule checks.
    const auto failed = second->Start();
    ASSERT_FALSE(failed.has_value());
    EXPECT_FALSE(IsGatewayError(failed.error(), DdsGwError::PreconditionNotMet));

    const auto retry = second->Start();
    ASSERT_FALSE(retry.has_value());
    EXPECT_TRUE(IsGatewayError(retry.error(), DdsGwError::PreconditionNotMet));
}

TEST(SocomTransportStart, GatewaydDoesNotWaitForDdsd)
{
    const auto transport = PreparedOrFail(TransportRole::kGatewayd, MakeTestConfig());
    ASSERT_NE(transport, nullptr);
    RegisterNoOpHandlers(*transport);

    // Nobody listens on this channel: Start() returns at once and the binding connects later,
    // in the background.
    const auto begin = std::chrono::steady_clock::now();
    const auto result = transport->Start();
    const auto duration = std::chrono::steady_clock::now() - begin;

    EXPECT_TRUE(result.has_value());
    EXPECT_LT(duration, std::chrono::seconds{2});
}

TEST(SocomTransportStart, DdsdDoesNotWaitForGatewayd)
{
    const auto transport = PreparedOrFail(TransportRole::kDdsd, MakeTestConfig());
    ASSERT_NE(transport, nullptr);
    RegisterNoOpHandlers(*transport);

    EXPECT_TRUE(transport->Start().has_value());
}

}  // namespace
}  // namespace dds_gateway::network::test
