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

#include "score/dds_gateway/include/gatewayd/GatewayRuntime.h"
#include "score/dds_gateway/include/error/DdsGwError.h"

namespace dds_gateway::test {

namespace {

config::ParsedConfig CreateTestConfig() {
    config::ParsedConfig config{};
    config.local_provider_id = 20001;
    config.transport.channel_name = "test_gw_channel";
    config.transport.max_ipc_message_bytes = 32768;  // must hold the binding's Connect message (~9.4 KB)
    config.transport.min_slots_per_service = 2;
    config.transport.max_slots_per_service = 4;
    return config;
}

runtime::RuntimeCapacity CreateTestCapacity() {
    runtime::RuntimeCapacity capacity{};
    // Must match the configuration (no services): the transport rejects a mismatch.
    capacity.local_services = 0;
    capacity.remote_services = 0;
    capacity.max_cdr_sample_bytes = 512;
    capacity.max_native_sample_bytes = 256;
    return capacity;
}

} // namespace

TEST(GatewayRuntimeTest, CreateFailsIfMaxIpcBytesZero) {
    auto config = CreateTestConfig();
    config.transport.max_ipc_message_bytes = 0; // Invalid!

    dds::TypeRegistry types;
    auto capacity = CreateTestCapacity();

    auto runtime_res = GatewayRuntime::Create(std::move(config), std::move(types), capacity);
    EXPECT_FALSE(runtime_res.has_value());
    EXPECT_EQ(runtime_res.error(), ::dds::DdsGwError::BadParameter);
}

TEST(GatewayRuntimeTest, CreateSucceedsWithValidInputs) {
    auto config = CreateTestConfig();
    dds::TypeRegistry types;
    auto capacity = CreateTestCapacity();

    auto runtime_res = GatewayRuntime::Create(std::move(config), std::move(types), capacity);
    ASSERT_TRUE(runtime_res.has_value());
    EXPECT_NE(runtime_res.value(), nullptr);
    EXPECT_EQ(runtime_res.value()->Capacity().max_cdr_sample_bytes, 512U);
}

TEST(GatewayRuntimeTest, StartAndShutdownLifecycle) {
    auto config = CreateTestConfig();
    dds::TypeRegistry types;
    auto capacity = CreateTestCapacity();

    auto runtime_res = GatewayRuntime::Create(std::move(config), std::move(types), capacity);
    ASSERT_TRUE(runtime_res.has_value());
    auto runtime = std::move(runtime_res).value();

    auto start_res = runtime->Start();
    EXPECT_TRUE(start_res.has_value());

    // Calling Start again must return PreconditionNotMet
    auto second_start = runtime->Start();
    EXPECT_FALSE(second_start.has_value());
    EXPECT_EQ(second_start.error(), ::dds::DdsGwError::PreconditionNotMet);

    // Orderly shutdown
    runtime->Shutdown();

    // Idempotent shutdown: calling Shutdown again should be safe
    runtime->Shutdown();
}

TEST(GatewayRuntimeTest, DestructorCallsShutdownCleanly) {
    auto config = CreateTestConfig();
    dds::TypeRegistry types;
    auto capacity = CreateTestCapacity();

    auto runtime_res = GatewayRuntime::Create(std::move(config), std::move(types), capacity);
    ASSERT_TRUE(runtime_res.has_value());
    auto runtime = std::move(runtime_res).value();

    EXPECT_TRUE(runtime->Start().has_value());
    // Destructor runs when runtime leaves scope without explicit Shutdown
}

} // namespace dds_gateway::test
