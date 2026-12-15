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

#include <gtest/gtest.h>

#include "score/mw/com/runtime.h"
#include "score/mw/com/impl/runtime.h"

#include "score/dds_gateway/include/gatewayd/LocalServiceManager.h"
#include "score/dds_gateway/include/configparser/Config.h"
#include "score/dds_gateway/include/types/GatewayTypes.h"
#include "score/dds_gateway/include/types/TypeRegistry.h"
#include "score/dds_gateway/include/types/DynamicType.h"
#include "score/dds_gateway/include/gatewayd/serialization/DynamicSerializer.h"
#include "score/dds_gateway/include/network/SocomTransport.h"
#include "score/dds_gateway/include/runtime/RuntimeCapacity.h"
#include "score/dds_gateway/include/error/DdsGwError.h"

#include <unistd.h>

#include <string>

namespace dds_gateway::service {

class LocalServiceManagerTest : public ::testing::Test {
public:
    static bool IsInitialized(const LocalServiceManager& m) { return m.initialized_; }
    static bool IsConnected(const LocalServiceManager& m) { return m.connected_; }
    static bool IsStopping(const LocalServiceManager& m) { return m.stopping_; }
    static ConnectionEpoch GetEpoch(const LocalServiceManager& m) { return m.connection_epoch_; }
    static std::size_t RegistrySize(const LocalServiceManager& m) { return m.registry_.size(); }
    static std::size_t SnapshotSize(const LocalServiceManager& m) { return m.snapshot_.size(); }
    static const auto& GetSnapshot(const LocalServiceManager& m) { return m.snapshot_; }
    static void TriggerDiscoveryChanged(
        LocalServiceManager& m,
        ServiceKey service,
        const LocalServiceManager::DiscoveredHandles& handles) {
        m.OnDiscoveryChanged(service, handles);
    }
    // What a discovered offer (available) or StopOffer (not available) does to a snapshot row.
    static void SetLocalAvailability(LocalServiceManager& m, std::size_t index, bool available) {
        std::lock_guard<std::mutex> lock(m.publication_mutex_);
        auto& state = m.snapshot_[index];
        state.available = available;
        state.publication_pending = true;
        state.attempts = 0U;
    }
    static score::Result<void> PublishEntry(LocalServiceManager& m, std::size_t index) {
        std::lock_guard<std::mutex> lock(m.publication_mutex_);
        return m.PublishSnapshotEntry(index, m.connection_epoch_);
    }

protected:
    void SetUp() override {
        network::TransportConfig transport_cfg{};
        transport_cfg.channel_name = "test_gw_channel";
        auto transport_res = network::SocomTransport::Create(network::TransportRole::kGatewayd, transport_cfg);
        ASSERT_TRUE(transport_res.has_value());
        transport_ = std::move(transport_res).value();

        // Register dummy types for Type1 and Type2
        std::vector<dds::DynamicMember> m1;
        dds::DynamicMember member1{};
        member1.name = "val";
        member1.member_id = 0;
        member1.kind = dds::DataTypeKind::kUint32;
        m1.push_back(std::move(member1));
        dds::TypeSizeBounds bounds1{4, 8, 8, true, true};
        auto t1 = std::make_unique<dds::DynamicType>("Type1", "Type1", "dds::Type1", dds::DataRepresentation::kXcdr1, 4, std::move(m1), bounds1);
        ASSERT_TRUE(types_.Add(std::move(t1)).has_value());

        std::vector<dds::DynamicMember> m2;
        dds::DynamicMember member2{};
        member2.name = "val";
        member2.member_id = 0;
        member2.kind = dds::DataTypeKind::kUint32;
        m2.push_back(std::move(member2));
        dds::TypeSizeBounds bounds2{4, 8, 8, true, true};
        auto t2 = std::make_unique<dds::DynamicType>("Type2", "Type2", "dds::Type2", dds::DataRepresentation::kXcdr1, 4, std::move(m2), bounds2);
        ASSERT_TRUE(types_.Add(std::move(t2)).has_value());
    }

    config::ParsedConfig CreateTestConfig() {
        config::ParsedConfig cfg{};
        cfg.local_provider_id = 1U;

        config::ServiceGroup group1{};
        group1.key = ServiceKey{1001U, 1U};
        group1.instance_specifier = "Port/Service1";
        group1.expected_provider_id = 1U;

        config::EventGroup ev1{};
        ev1.event_id = 10U;
        ev1.event_name = "Event1";
        ev1.data_type_id = "Type1";
        ev1.queue_depth = 5U;
        group1.events.push_back(ev1);

        config::ServiceGroup group2{};
        group2.key = ServiceKey{1002U, 2U};
        group2.instance_specifier = "Port/Service2";
        group2.expected_provider_id = 1U;

        config::EventGroup ev2{};
        ev2.event_id = 20U;
        ev2.event_name = "Event2";
        ev2.data_type_id = "Type2";
        ev2.queue_depth = 5U;
        group2.events.push_back(ev2);

        cfg.local_services.push_back(group1);
        cfg.local_services.push_back(group2);
        return cfg;
    }

    // The real startup order (GatewayRuntime): the transport builds its resource table
    // BEFORE LocalServiceManager::Initialize() resolves each service's index in it.
    void PrepareTransport(const config::ParsedConfig& cfg) {
        runtime::RuntimeCapacity capacity{};
        capacity.local_services = cfg.local_services.size();
        capacity.remote_services = cfg.remote_services.size();
        ASSERT_TRUE(transport_->PrepareStorage(cfg, types_, capacity).has_value());
    }

    // A started gatewayd transport without ddsd: offers are refused until link-up,
    // withdraws are accepted.
    void StartTransportWithoutDdsd() {
        transport_->SetLinkUpHandler([]() {});
        transport_->SetLinkDownHandler([]() {});
        transport_->SetAvailabilityHandler([](ProviderId, ServiceKey, bool) {});
        transport_->SetDataHandler([](ProviderId, ServiceKey, EventId, ByteView) {});
        ASSERT_TRUE(transport_->Start().has_value());
    }

    void TearDown() override {
        if (transport_) {
            transport_->StopAndDrain();
            transport_.reset();
        }
        auto spec = score::mw::com::InstanceSpecifier::Create("bridged_dds_gw_heartbeat_g2d");
        if (spec.has_value()) {
            auto ids = score::mw::com::runtime::ResolveInstanceIDs(spec.value());
            if (ids.has_value()) {
                for (const auto& id : ids.value()) {
                    (void)score::mw::com::impl::Runtime::getInstance().GetServiceDiscovery().StopOfferService(id);
                }
            }
        }
    }

    dds::TypeRegistry types_;
    dds::DynamicSerializer serializer_;
    std::unique_ptr<network::SocomTransport> transport_;
};

// -----------------------------------------------------------------------------
// Unit Tests for LocalServiceManager
// -----------------------------------------------------------------------------

TEST_F(LocalServiceManagerTest, InitializeBuildsRegistryAndSnapshot) {
    auto cfg = CreateTestConfig();
    ASSERT_NO_FATAL_FAILURE(PrepareTransport(cfg));
    LocalServiceManager manager(cfg, types_, serializer_, *transport_);

    auto init_result = manager.Initialize();
    ASSERT_TRUE(init_result.has_value());

    EXPECT_TRUE(IsInitialized(manager));
    EXPECT_EQ(RegistrySize(manager), 2U);
    EXPECT_EQ(SnapshotSize(manager), 2U);

    const auto& snapshot = GetSnapshot(manager);
    EXPECT_FALSE(snapshot[0].available);
    EXPECT_FALSE(snapshot[1].available);

    EXPECT_EQ(snapshot[0].service_index, 0U);
    EXPECT_EQ(snapshot[1].service_index, 1U);

    // Repeated call to Initialize is idempotent
    auto second_init = manager.Initialize();
    EXPECT_TRUE(second_init.has_value());
    EXPECT_EQ(RegistrySize(manager), 2U);
}

TEST_F(LocalServiceManagerTest, InitializeSkipsAServiceTheTransportDoesNotKnow) {
    // Service2 is identified with provider 2, but the transport's table holds every local
    // service under local_provider_id (1): ResolveService() fails for it. It must be skipped.
    // Using its snapshot position as the index instead could pick ANOTHER service's entry
    // in the transport's table, and offer that service to ddsd.
    auto cfg = CreateTestConfig();
    cfg.local_services[1].expected_provider_id = 2U;
    ASSERT_NO_FATAL_FAILURE(PrepareTransport(cfg));
    LocalServiceManager manager(cfg, types_, serializer_, *transport_);

    ASSERT_TRUE(manager.Initialize().has_value());

    EXPECT_EQ(RegistrySize(manager), 1U);
    ASSERT_EQ(SnapshotSize(manager), 1U);
    EXPECT_EQ(GetSnapshot(manager)[0].service_index, 0U);  // Service1's own entry
}

TEST_F(LocalServiceManagerTest, AnOfferWaitsForDdsdWithoutUsingAnAttempt) {
    // Without ddsd the transport refuses every offer, and OnDdsdConnected() publishes it at
    // link-up. Waiting is not a failure: an offer must not use up the kMaxPublicationAttempts
    // of its state change, or the service could never be offered once ddsd arrives.
    auto cfg = CreateTestConfig();
    ASSERT_NO_FATAL_FAILURE(PrepareTransport(cfg));
    LocalServiceManager manager(cfg, types_, serializer_, *transport_);
    ASSERT_TRUE(manager.Initialize().has_value());
    ASSERT_NO_FATAL_FAILURE(StartTransportWithoutDdsd());
    ASSERT_FALSE(IsConnected(manager));

    SetLocalAvailability(manager, 0U, true);
    for (int publication = 0; publication < 5; ++publication) {
        EXPECT_TRUE(PublishEntry(manager, 0U).has_value());
    }

    EXPECT_FALSE(GetSnapshot(manager)[0].publication_pending);  // reached the transport
    EXPECT_EQ(GetSnapshot(manager)[0].attempts, 0U);
}

TEST_F(LocalServiceManagerTest, AWithdrawReachesTheTransportWithoutDdsd) {
    // The counterpart: a withdraw needs no link. It must be applied at once, or ddsd would
    // see the stale offer for a moment when it connects.
    auto cfg = CreateTestConfig();
    ASSERT_NO_FATAL_FAILURE(PrepareTransport(cfg));
    LocalServiceManager manager(cfg, types_, serializer_, *transport_);
    ASSERT_TRUE(manager.Initialize().has_value());
    ASSERT_NO_FATAL_FAILURE(StartTransportWithoutDdsd());

    SetLocalAvailability(manager, 0U, false);
    EXPECT_TRUE(PublishEntry(manager, 0U).has_value());

    EXPECT_FALSE(GetSnapshot(manager)[0].publication_pending);
}

TEST_F(LocalServiceManagerTest, StartDiscoveryFailsIfNotInitialized) {
    auto cfg = CreateTestConfig();
    LocalServiceManager manager(cfg, types_, serializer_, *transport_);

    // Calling StartDiscovery before Initialize must fail
    auto disc_result = manager.StartDiscovery();
    EXPECT_FALSE(disc_result.has_value());
    EXPECT_EQ(disc_result.error().Message(), "Component has not been initialized");
}

TEST_F(LocalServiceManagerTest, DdsdConnectionAndDisconnectionLifecycle) {
    auto cfg = CreateTestConfig();
    ASSERT_NO_FATAL_FAILURE(PrepareTransport(cfg));
    LocalServiceManager manager(cfg, types_, serializer_, *transport_);

    ASSERT_TRUE(manager.Initialize().has_value());
    EXPECT_FALSE(IsConnected(manager));

    // Connect with epoch 1
    auto conn_res = manager.OnDdsdConnected(1U);
    EXPECT_TRUE(conn_res.has_value());
    EXPECT_TRUE(IsConnected(manager));
    EXPECT_EQ(GetEpoch(manager), 1U);

    // Stale disconnect from old epoch 0 should be ignored
    manager.OnDdsdDisconnected(0U);
    EXPECT_TRUE(IsConnected(manager));

    // Valid disconnect from active epoch 1
    manager.OnDdsdDisconnected(1U);
    EXPECT_FALSE(IsConnected(manager));

    // Reconnection with new epoch 2
    auto reconn_res = manager.OnDdsdConnected(2U);
    EXPECT_TRUE(reconn_res.has_value());
    EXPECT_TRUE(IsConnected(manager));
    EXPECT_EQ(GetEpoch(manager), 2U);
}

TEST_F(LocalServiceManagerTest, ShutdownCleansUpState) {
    auto cfg = CreateTestConfig();
    ASSERT_NO_FATAL_FAILURE(PrepareTransport(cfg));
    LocalServiceManager manager(cfg, types_, serializer_, *transport_);

    ASSERT_TRUE(manager.Initialize().has_value());
    ASSERT_TRUE(manager.OnDdsdConnected(1U).has_value());

    manager.Shutdown();

    EXPECT_FALSE(IsConnected(manager));
    EXPECT_TRUE(IsStopping(manager));
    for (const auto& state : GetSnapshot(manager)) {
        EXPECT_FALSE(state.available);
    }
}

TEST_F(LocalServiceManagerTest, OnDiscoveryChangedStopOfferTransitionsToUnavailable) {
    auto cfg = CreateTestConfig();
    ASSERT_NO_FATAL_FAILURE(PrepareTransport(cfg));
    LocalServiceManager manager(cfg, types_, serializer_, *transport_);

    ASSERT_TRUE(manager.Initialize().has_value());
    ASSERT_TRUE(manager.OnDdsdConnected(1U).has_value());

    // StopOffer notification (empty handles) for Service 1001/1
    TriggerDiscoveryChanged(manager, ServiceKey{1001U, 1U}, {});

    const auto& snapshot = GetSnapshot(manager);
    EXPECT_FALSE(snapshot[0].available);

    // StopOffer notification for an unregistered service must be safely ignored without crash
    TriggerDiscoveryChanged(manager, ServiceKey{9999U, 1U}, {});
}

} // namespace dds_gateway::service
