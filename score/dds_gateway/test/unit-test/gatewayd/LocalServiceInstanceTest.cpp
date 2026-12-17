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
#include <gmock/gmock.h>

#include <chrono>
#include <thread>
#include <atomic>
#include <vector>

#include "score/dds_gateway/include/gatewayd/LocalServiceInstance.h"
#include "score/dds_gateway/include/types/GatewayTypes.h"
#include "score/dds_gateway/include/types/TypeRegistry.h"
#include "score/dds_gateway/include/types/DynamicType.h"
#include "score/dds_gateway/include/gatewayd/serialization/DynamicSerializer.h"
#include "score/dds_gateway/include/network/SocomTransport.h"
#include "score/dds_gateway/include/configparser/Config.h"
#include "score/dds_gateway/include/error/DdsGwError.h"

namespace dds_gateway::service {

class LocalServiceInstanceTest : public ::testing::Test {
public:
    using CallbackState = LocalServiceInstance::CallbackState;
    using CallbackAdmission = LocalServiceInstance::CallbackAdmission;
    using ForwardAdmission = LocalServiceInstance::ForwardAdmission;
};

// -----------------------------------------------------------------------------
// CallbackState Unit Tests
// -----------------------------------------------------------------------------

TEST_F(LocalServiceInstanceTest, CallbackStateInitialClosedState) {
    auto state = std::make_shared<CallbackState>();
    auto* dummy_owner = reinterpret_cast<LocalServiceInstance*>(0x1000);
    state->owner = dummy_owner;

    // Initially not accepting, TryEnter should return nullptr
    EXPECT_EQ(state->TryEnter(), nullptr);
    EXPECT_EQ(state->in_flight, 0U);
}

TEST_F(LocalServiceInstanceTest, CallbackStateOpenAndEnterLeave) {
    auto state = std::make_shared<CallbackState>();
    auto* dummy_owner = reinterpret_cast<LocalServiceInstance*>(0x1000);
    state->owner = dummy_owner;

    state->Open();

    // Now accepting
    LocalServiceInstance* entered = state->TryEnter();
    EXPECT_EQ(entered, dummy_owner);
    EXPECT_EQ(state->in_flight, 1U);

    // Second admission
    LocalServiceInstance* entered2 = state->TryEnter();
    EXPECT_EQ(entered2, dummy_owner);
    EXPECT_EQ(state->in_flight, 2U);

    // Leave
    state->Leave();
    EXPECT_EQ(state->in_flight, 1U);

    state->Leave();
    EXPECT_EQ(state->in_flight, 0U);
}

TEST_F(LocalServiceInstanceTest, CallbackStateCloseRejectsNewEntries) {
    auto state = std::make_shared<CallbackState>();
    auto* dummy_owner = reinterpret_cast<LocalServiceInstance*>(0x1000);
    state->owner = dummy_owner;

    state->Open();
    EXPECT_EQ(state->TryEnter(), dummy_owner);
    EXPECT_EQ(state->in_flight, 1U);

    // Close state
    state->Close();
    EXPECT_EQ(state->TryEnter(), nullptr);
    // In-flight count remains 1 until the existing callback leaves
    EXPECT_EQ(state->in_flight, 1U);

    state->Leave();
    EXPECT_EQ(state->in_flight, 0U);
}

TEST_F(LocalServiceInstanceTest, CallbackStateDetachClearsOwner) {
    auto state = std::make_shared<CallbackState>();
    auto* dummy_owner = reinterpret_cast<LocalServiceInstance*>(0x1000);
    state->owner = dummy_owner;

    state->Open();
    state->Close();
    state->Detach();

    EXPECT_EQ(state->owner, nullptr);
    EXPECT_EQ(state->TryEnter(), nullptr);
}

TEST_F(LocalServiceInstanceTest, CallbackAdmissionRAIIBehavior) {
    auto state = std::make_shared<CallbackState>();
    auto* dummy_owner = reinterpret_cast<LocalServiceInstance*>(0x1000);
    state->owner = dummy_owner;

    // Closed state: admission fails
    {
        CallbackAdmission admission(state);
        EXPECT_FALSE(admission);
        EXPECT_EQ(admission.Owner(), nullptr);
        EXPECT_EQ(state->in_flight, 0U);
    }

    // Open state: admission succeeds
    state->Open();
    {
        CallbackAdmission admission(state);
        EXPECT_TRUE(admission);
        EXPECT_EQ(admission.Owner(), dummy_owner);
        EXPECT_EQ(state->in_flight, 1U);
    }
    // Destruction decrements in_flight
    EXPECT_EQ(state->in_flight, 0U);
}

TEST_F(LocalServiceInstanceTest, CallbackStateConcurrentDrain) {
    auto state = std::make_shared<CallbackState>();
    auto* dummy_owner = reinterpret_cast<LocalServiceInstance*>(0x1000);
    state->owner = dummy_owner;
    state->Open();

    constexpr int kNumThreads = 5;
    std::atomic<int> started_count{0};
    std::atomic<bool> allow_finish{false};
    std::vector<std::thread> threads;

    for (int i = 0; i < kNumThreads; ++i) {
        threads.emplace_back([&]() {
            CallbackAdmission admission(state);
            if (admission) {
                started_count++;
                while (!allow_finish.load()) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(5));
                }
            }
        });
    }

    // Wait until all threads entered
    while (started_count.load() < kNumThreads) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    EXPECT_EQ(state->in_flight, static_cast<std::size_t>(kNumThreads));

    // Close callbacks - no new callbacks can enter
    state->Close();
    EXPECT_EQ(state->TryEnter(), nullptr);

    // Start a drain thread
    std::atomic<bool> drain_completed{false};
    std::thread drain_thread([&]() {
        state->WaitForDrain();
        drain_completed.store(true);
    });

    // While threads are still holding admission, drain must not complete
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    EXPECT_FALSE(drain_completed.load());

    // Release threads
    allow_finish.store(true);

    drain_thread.join();
    EXPECT_TRUE(drain_completed.load());
    EXPECT_EQ(state->in_flight, 0U);

    for (auto& t : threads) {
        t.join();
    }
}

// -----------------------------------------------------------------------------
// Two-Phase Initialization & BindProxy Unit Tests
// -----------------------------------------------------------------------------

TEST_F(LocalServiceInstanceTest, InitializePreallocatesContextsWithoutProxy) {
    dds::TypeRegistry types;
    dds::DynamicSerializer serializer;
    network::TransportConfig transport_cfg{};
    auto transport_res = network::SocomTransport::Create(network::TransportRole::kGatewayd, transport_cfg);
    ASSERT_TRUE(transport_res.has_value());
    auto transport = std::move(transport_res).value();

    std::vector<dds::DynamicMember> members;
    dds::DynamicMember m{};
    m.name = "val";
    m.member_id = 0;
    m.kind = dds::DataTypeKind::kUint32;
    members.push_back(std::move(m));
    dds::TypeSizeBounds bounds{4, 8, 8, true, true};
    auto type = std::make_unique<dds::DynamicType>("T1", "T1", "dds::T1", dds::DataRepresentation::kXcdr1, 4, std::move(members), bounds);
    ASSERT_TRUE(types.Add(std::move(type)).has_value());

    config::ServiceGroup group{};
    group.key = ServiceKey{100, 1};
    config::EventGroup ev{};
    ev.event_id = 1;
    ev.event_name = "Event1";
    ev.data_type_id = "T1";
    group.events.push_back(ev);

    auto init_res = LocalServiceInstance::Initialize(group, types, serializer, *transport, /*service_index=*/0U);
    ASSERT_TRUE(init_res.has_value());
    auto instance = std::move(init_res).value();

    EXPECT_FALSE(instance->HasBoundProxy());
    EXPECT_EQ(instance->Key(), group.key);

    // Calling Subscribe before BindProxy must fail safely
    auto sub_res = instance->Subscribe();
    EXPECT_FALSE(sub_res.has_value());
    EXPECT_EQ(sub_res.error().Message(), "A precondition was not met");
}

TEST_F(LocalServiceInstanceTest, InitializeRejectsUnknownDataType) {
    dds::TypeRegistry types; // empty registry
    dds::DynamicSerializer serializer;
    network::TransportConfig transport_cfg{};
    auto transport_res = network::SocomTransport::Create(network::TransportRole::kGatewayd, transport_cfg);
    ASSERT_TRUE(transport_res.has_value());
    auto transport = std::move(transport_res).value();

    config::ServiceGroup group{};
    group.key = ServiceKey{100, 1};
    config::EventGroup ev{};
    ev.event_id = 1;
    ev.event_name = "Event1";
    ev.data_type_id = "NonExistentType";
    group.events.push_back(ev);

    auto init_res = LocalServiceInstance::Initialize(group, types, serializer, *transport, /*service_index=*/0U);
    EXPECT_FALSE(init_res.has_value());
    EXPECT_EQ(init_res.error().Message(), "Dynamic type not found");
}

TEST_F(LocalServiceInstanceTest, InitializeRejectsDuplicateEventId) {
    dds::TypeRegistry types;
    dds::DynamicSerializer serializer;
    network::TransportConfig transport_cfg{};
    auto transport_res = network::SocomTransport::Create(network::TransportRole::kGatewayd, transport_cfg);
    ASSERT_TRUE(transport_res.has_value());
    auto transport = std::move(transport_res).value();

    std::vector<dds::DynamicMember> members;
    dds::DynamicMember m{};
    m.name = "val";
    m.member_id = 0;
    m.kind = dds::DataTypeKind::kUint32;
    members.push_back(std::move(m));
    dds::TypeSizeBounds bounds{4, 8, 8, true, true};
    auto type = std::make_unique<dds::DynamicType>("T1", "T1", "dds::T1", dds::DataRepresentation::kXcdr1, 4, std::move(members), bounds);
    ASSERT_TRUE(types.Add(std::move(type)).has_value());

    config::ServiceGroup group{};
    group.key = ServiceKey{100, 1};

    config::EventGroup ev1{};
    ev1.event_id = 1; // Duplicate event_id!
    ev1.event_name = "Event1";
    ev1.data_type_id = "T1";
    group.events.push_back(ev1);

    config::EventGroup ev2{};
    ev2.event_id = 1; // Duplicate event_id!
    ev2.event_name = "Event2";
    ev2.data_type_id = "T1";
    group.events.push_back(ev2);

    auto init_res = LocalServiceInstance::Initialize(group, types, serializer, *transport, /*service_index=*/0U);
    EXPECT_FALSE(init_res.has_value());
    EXPECT_EQ(init_res.error().Message(), "Duplicate event ID configured in service");
}

} // namespace dds_gateway::service
