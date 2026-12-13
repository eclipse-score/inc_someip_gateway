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

#include <filesystem>
#include <fstream>

#include "score/mw/com/runtime.h"
#include "score/mw/com/impl/runtime.h"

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

class GatewayRuntimeTest : public ::testing::Test {
protected:
    static void SetUpTestSuite() {
        std::error_code ec;
        std::filesystem::create_directories("etc", ec);
        std::ofstream ofs("etc/mw_com_config.json");
        ofs << "{\n"
               "  \"global\": {\n"
               "    \"applicationID\": 20001\n"
               "  },\n"
               "  \"serviceTypes\": [\n"
               "    {\n"
               "      \"serviceTypeName\": \"/score/someip/SomeipdService\",\n"
               "      \"version\": { \"major\": 1, \"minor\": 0 },\n"
               "      \"bindings\": [\n"
               "        {\n"
               "          \"binding\": \"SHM\",\n"
               "          \"serviceId\": 6400,\n"
               "          \"methods\": [\n"
               "            { \"methodName\": \"AddServiceConfiguration\", \"methodId\": 1 }\n"
               "          ]\n"
               "        }\n"
               "      ]\n"
               "    }\n"
               "  ],\n"
               "  \"serviceInstances\": [\n"
               "    {\n"
               "      \"instanceSpecifier\": \"test_gw_channel\",\n"
               "      \"serviceTypeName\": \"/score/someip/SomeipdService\",\n"
               "      \"version\": { \"major\": 1, \"minor\": 0 },\n"
               "      \"instances\": [\n"
               "        {\n"
               "          \"instanceId\": 1,\n"
               "          \"asil-level\": \"QM\",\n"
               "          \"binding\": \"SHM\",\n"
               "          \"methods\": [\n"
               "            { \"methodName\": \"AddServiceConfiguration\", \"queueSize\": 1 }\n"
               "          ]\n"
               "        }\n"
               "      ]\n"
               "    }\n"
               "  ]\n"
               "}";
        ofs.close();
    }

    static void TearDownTestSuite() {
        std::error_code ec;
        std::filesystem::remove("etc/mw_com_config.json", ec);
    }

    void TearDown() override {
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
};

TEST_F(GatewayRuntimeTest, CreateFailsIfMaxIpcBytesZero) {
    auto config = CreateTestConfig();
    config.transport.max_ipc_message_bytes = 0; // Invalid!

    dds::TypeRegistry types;
    auto capacity = CreateTestCapacity();

    auto runtime_res = GatewayRuntime::Create(std::move(config), std::move(types), capacity);
    EXPECT_FALSE(runtime_res.has_value());
    EXPECT_EQ(runtime_res.error(), ::dds::DdsGwError::BadParameter);
}

TEST_F(GatewayRuntimeTest, CreateSucceedsWithValidInputs) {
    auto config = CreateTestConfig();
    dds::TypeRegistry types;
    auto capacity = CreateTestCapacity();

    auto runtime_res = GatewayRuntime::Create(std::move(config), std::move(types), capacity);
    ASSERT_TRUE(runtime_res.has_value());
    EXPECT_NE(runtime_res.value(), nullptr);
    EXPECT_EQ(runtime_res.value()->Capacity().max_cdr_sample_bytes, 512U);
}

TEST_F(GatewayRuntimeTest, StartAndShutdownLifecycle) {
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

TEST_F(GatewayRuntimeTest, DestructorCallsShutdownCleanly) {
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
