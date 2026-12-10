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

#include "score/dds_gateway/include/types/TypeCompiler.h"
#include "score/dds_gateway/include/types/TypeHelpers.h"
#include "score/dds_gateway/include/types/TypeRegistry.h"
#include "score/dds_gateway/include/types/TypeRegistryBuilder.h"
#include "score/dds_gateway/include/gatewayd/serialization/DynamicSerializer.h"
#include "score/dds_gateway/include/error/DdsGwError.h"
#include "score/json/json_parser.h"

namespace dds_gateway::dds::test {

TEST(TypeHelpersTest, CheckedAlignCalculations) {
    std::size_t out = 0U;
    EXPECT_TRUE(CheckedAlign(0U, 4U, out));
    EXPECT_EQ(out, 0U);

    EXPECT_TRUE(CheckedAlign(1U, 4U, out));
    EXPECT_EQ(out, 4U);

    EXPECT_TRUE(CheckedAlign(2U, 4U, out));
    EXPECT_EQ(out, 4U);

    EXPECT_TRUE(CheckedAlign(3U, 4U, out));
    EXPECT_EQ(out, 4U);

    EXPECT_TRUE(CheckedAlign(4U, 4U, out));
    EXPECT_EQ(out, 4U);

    EXPECT_TRUE(CheckedAlign(5U, 8U, out));
    EXPECT_EQ(out, 8U);

    // Non-power of two should fail
    EXPECT_FALSE(CheckedAlign(7U, 0U, out));
    EXPECT_FALSE(CheckedAlign(7U, 3U, out));
}

TEST(TypeCompilerTest, CompileSimpleStruct) {
    TypeCompiler compiler;
    TypeRegistry registry;

    const std::string json_str = R"([
        {"name": "door_id", "kind": "uint8"},
        {"name": "is_open", "kind": "bool"}
    ])";

    score::json::JsonParser parser;
    auto parse_res = parser.FromBuffer(json_str);
    ASSERT_TRUE(parse_res.has_value());

    score::json::Object def_obj;
    def_obj.emplace("typeDefinition", std::move(parse_res).value());

    auto result = compiler.Compile(def_obj, "DoorStatus",
                                   "com::example::DoorStatus",
                                   DataRepresentation::kXcdr1, registry);
    ASSERT_TRUE(result.has_value());
    const auto& dynamic_type = result.value();

    EXPECT_EQ(dynamic_type->Id(), "DoorStatus");
    EXPECT_EQ(dynamic_type->DdsTypeName(), "com::example::DoorStatus");
    EXPECT_EQ(dynamic_type->Alignment(), 1U);

    const auto& bounds = dynamic_type->SizeBounds();
    EXPECT_EQ(bounds.native_bytes, 2U);
    // CDR: 4 byte header + 4 byte aligned body (uint8 + bool padded to 4) = 8 bytes
    EXPECT_EQ(bounds.max_xcdr1_bytes, 8U);
    EXPECT_TRUE(bounds.supports_xcdr1);
}

TEST(TypeCompilerTest, CompileStructWithNativeAndCdrPadding) {
    TypeCompiler compiler;
    TypeRegistry registry;

    const std::string json_str = R"([
        {"name": "id", "kind": "uint8"},
        {"name": "speed", "kind": "uint32"}
    ])";

    score::json::JsonParser parser;
    auto parse_res = parser.FromBuffer(json_str);
    ASSERT_TRUE(parse_res.has_value());

    score::json::Object def_obj;
    def_obj.emplace("typeDefinition", std::move(parse_res).value());

    auto result = compiler.Compile(def_obj, "VehicleSpeed",
                                   "com::example::VehicleSpeed",
                                   DataRepresentation::kXcdr1, registry);
    ASSERT_TRUE(result.has_value());
    const auto& dynamic_type = result.value();

    EXPECT_EQ(dynamic_type->Alignment(), 4U);

    const auto& bounds = dynamic_type->SizeBounds();
    // Native: offset 0 (uint8) + 3 padding + offset 4 (uint32) = 8 bytes
    EXPECT_EQ(bounds.native_bytes, 8U);
    // CDR: offset 4 (header) + 1 (uint8) + 3 padding + 4 (uint32) = 12 bytes
    EXPECT_EQ(bounds.max_xcdr1_bytes, 12U);
}

TEST(TypeCompilerTest, CompileBoundedString) {
    TypeCompiler compiler;
    TypeRegistry registry;

    score::json::JsonParser parser;
    auto parse_res = parser.FromBuffer(R"([
        {"name": "code", "kind": "string", "max_length": 31}
    ])");
    ASSERT_TRUE(parse_res.has_value());

    score::json::Object def_obj;
    def_obj.emplace("typeDefinition", std::move(parse_res).value());

    auto result = compiler.Compile(def_obj, "CodeMessage", "com::CodeMessage",
                                   DataRepresentation::kXcdr1, registry);
    ASSERT_TRUE(result.has_value());
    const auto& dynamic_type = result.value();

    // Native string is char[max_length + 1] -> 31 + 1 = 32 bytes
    EXPECT_EQ(dynamic_type->SizeBounds().native_bytes, 32U);
    EXPECT_EQ(dynamic_type->Members()[0].max_length, 31U);
}

TEST(TypeCompilerTest, RejectEmptyOrInvalidInputs) {
    TypeCompiler compiler;
    TypeRegistry registry;

    score::json::Object empty_obj;
    empty_obj.emplace("typeDefinition", score::json::List{});
    auto res1 = compiler.Compile(empty_obj, "Empty", "com::Empty", DataRepresentation::kXcdr1, registry);
    EXPECT_FALSE(res1.has_value());

    score::json::JsonParser parser;
    auto invalid_member = parser.FromBuffer(R"([
        {"kind": "uint8"}
    ])");
    ASSERT_TRUE(invalid_member.has_value());
    score::json::Object invalid_obj;
    invalid_obj.emplace("typeDefinition", std::move(invalid_member).value());
    auto res2 = compiler.Compile(invalid_obj, "Invalid", "com::Invalid", DataRepresentation::kXcdr1, registry);
    EXPECT_FALSE(res2.has_value());

    // Disallowed keys like 'members' or 'fields' must be rejected
    auto legacy_obj = parser.FromBuffer(R"({"members": []})");
    ASSERT_TRUE(legacy_obj.has_value());
    const auto& leg = legacy_obj.value().As<score::json::Object>();
    ASSERT_TRUE(leg.has_value());
    auto res3 = compiler.Compile(leg.value().get(), "Legacy", "com::Legacy", DataRepresentation::kXcdr1, registry);
    EXPECT_FALSE(res3.has_value());
}

TEST(BuildTypeRegistryTest, CalculateMaxCdrFromLocalAndRemoteAndInitializeSlotSize) {
    config::ParsedConfig config;
    runtime::RuntimeCapacity capacity{};

    // Type 1: DoorStatus (uint8, bool) -> native = 2 bytes, CDR = 8 bytes
    config::TypeDefinition type1{};
    type1.id = "DoorStatus";
    type1.dds_type_name = "com::example::DoorStatus";
    type1.default_representation = DataRepresentation::kXcdr1;
    type1.definition = R"([{"name": "door_id", "kind": "uint8"}, {"name": "is_open", "kind": "bool"}])";
    config.data_types.push_back(std::move(type1));

    // Type 2: VehicleSpeed (uint8, uint32) -> native = 8 bytes, CDR = 12 bytes
    config::TypeDefinition type2{};
    type2.id = "VehicleSpeed";
    type2.dds_type_name = "com::example::VehicleSpeed";
    type2.default_representation = DataRepresentation::kXcdr1;
    type2.definition = R"([{"name": "id", "kind": "uint8"}, {"name": "speed", "kind": "uint32"}])";
    config.data_types.push_back(std::move(type2));

    // Local service event uses DoorStatus (CDR = 8)
    config::ServiceGroup local_svc{};
    local_svc.key = service::ServiceKey{100, 1};
    config::EventGroup local_ev{};
    local_ev.event_id = 1;
    local_ev.data_type_id = "DoorStatus";
    local_svc.events.push_back(std::move(local_ev));
    config.local_services.push_back(std::move(local_svc));

    // Remote service event uses VehicleSpeed (CDR = 12)
    config::ServiceGroup remote_svc{};
    remote_svc.key = service::ServiceKey{200, 1};
    remote_svc.expected_provider_id = 20002;
    config::EventGroup remote_ev{};
    remote_ev.event_id = 1;
    remote_ev.data_type_id = "VehicleSpeed";
    remote_svc.events.push_back(std::move(remote_ev));
    config.remote_services.push_back(std::move(remote_svc));

    config.transport.max_ipc_message_bytes = 32768;

    auto registry_res = BuildTypeRegistry(config, capacity);
    ASSERT_TRUE(registry_res.has_value());
    const auto& registry = registry_res.value();

    EXPECT_EQ(registry.Size(), 2U);
    // max_CDR must be max(local: 8, remote: 12) = 12
    EXPECT_EQ(capacity.max_cdr_sample_bytes, 12U);
    EXPECT_EQ(registry.MaxCdrSize(), 12U);
    // max_native must be max(local: 2, remote: 8) = 8
    EXPECT_EQ(capacity.max_native_sample_bytes, 8U);
}

TEST(BuildTypeRegistryTest, LocalLargerThanRemoteMaxCdr) {
    config::ParsedConfig config;
    runtime::RuntimeCapacity capacity{};

    // Type 1: DoorStatus (CDR = 8)
    config::TypeDefinition type1{};
    type1.id = "DoorStatus";
    type1.dds_type_name = "com::example::DoorStatus";
    type1.default_representation = DataRepresentation::kXcdr1;
    type1.definition = R"([{"name": "door_id", "kind": "uint8"}, {"name": "is_open", "kind": "bool"}])";
    config.data_types.push_back(std::move(type1));

    // Type 2: VehicleSpeed (CDR = 12)
    config::TypeDefinition type2{};
    type2.id = "VehicleSpeed";
    type2.dds_type_name = "com::example::VehicleSpeed";
    type2.default_representation = DataRepresentation::kXcdr1;
    type2.definition = R"([{"name": "id", "kind": "uint8"}, {"name": "speed", "kind": "uint32"}])";
    config.data_types.push_back(std::move(type2));

    // Local service event uses larger type (VehicleSpeed: CDR = 12)
    config::ServiceGroup local_svc{};
    local_svc.key = service::ServiceKey{100, 1};
    config::EventGroup local_ev{};
    local_ev.event_id = 1;
    local_ev.data_type_id = "VehicleSpeed";
    local_svc.events.push_back(std::move(local_ev));
    config.local_services.push_back(std::move(local_svc));

    // Remote service event uses smaller type (DoorStatus: CDR = 8)
    config::ServiceGroup remote_svc{};
    remote_svc.key = service::ServiceKey{200, 1};
    remote_svc.expected_provider_id = 20002;
    config::EventGroup remote_ev{};
    remote_ev.event_id = 1;
    remote_ev.data_type_id = "DoorStatus";
    remote_svc.events.push_back(std::move(remote_ev));
    config.remote_services.push_back(std::move(remote_svc));

    config.transport.max_ipc_message_bytes = 32768;

    auto registry_res = BuildTypeRegistry(config, capacity);
    ASSERT_TRUE(registry_res.has_value());
    const auto& registry = registry_res.value();

    EXPECT_EQ(capacity.max_cdr_sample_bytes, 12U);
    EXPECT_EQ(registry.MaxCdrSize(), 12U);
}

TEST(BuildTypeRegistryTest, RejectUnknownDataTypeInServiceGroup) {
    config::ParsedConfig config;
    runtime::RuntimeCapacity capacity{};

    config::ServiceGroup local_svc{};
    local_svc.key = service::ServiceKey{100, 1};
    config::EventGroup local_ev{};
    local_ev.event_id = 1;
    local_ev.data_type_id = "NonExistentType";
    local_svc.events.push_back(std::move(local_ev));
    config.local_services.push_back(std::move(local_svc));

    auto registry_res = BuildTypeRegistry(config, capacity);
    EXPECT_FALSE(registry_res.has_value());
    EXPECT_EQ(registry_res.error(), ::dds::DdsGwError::BadParameter);
}

TEST(BuildTypeRegistryTest, RejectMaxCdrExceedingTransportMaxIpcBytes) {
    config::ParsedConfig config;
    runtime::RuntimeCapacity capacity{};

    config::TypeDefinition type{};
    type.id = "VehicleSpeed";
    type.dds_type_name = "com::example::VehicleSpeed";
    type.default_representation = DataRepresentation::kXcdr1;
    type.definition = R"([{"name": "id", "kind": "uint8"}, {"name": "speed", "kind": "uint32"}])";
    config.data_types.push_back(std::move(type));

    config::ServiceGroup local_svc{};
    local_svc.key = service::ServiceKey{100, 1};
    config::EventGroup local_ev{};
    local_ev.event_id = 1;
    local_ev.data_type_id = "VehicleSpeed"; // CDR = 12
    local_svc.events.push_back(std::move(local_ev));
    config.local_services.push_back(std::move(local_svc));

    // Limit transport max_ipc_message_bytes to 8 (less than CDR 12)
    config.transport.max_ipc_message_bytes = 8;

    auto registry_res = BuildTypeRegistry(config, capacity);
    EXPECT_FALSE(registry_res.has_value());
    EXPECT_EQ(registry_res.error(), ::dds::DdsGwError::InvalidConfigurationValue);
}

TEST(DynamicSerializerIntegrationTest, SerializeAndDeserializeRoundTrip) {
    TypeCompiler compiler;
    TypeRegistry registry;

    score::json::JsonParser parser;
    auto parse_res = parser.FromBuffer(R"([
        {"name": "door_id", "kind": "uint8"},
        {"name": "is_open", "kind": "bool"}
    ])");
    ASSERT_TRUE(parse_res.has_value());

    score::json::Object def_obj;
    def_obj.emplace("typeDefinition", std::move(parse_res).value());

    auto compile_res = compiler.Compile(def_obj, "DoorStatus", "com::example::DoorStatus",
                                        DataRepresentation::kXcdr1, registry);
    ASSERT_TRUE(compile_res.has_value());
    const auto* type = compile_res.value().get();

    DynamicSerializer serializer{};

    // Native source sample in C++ layout
    struct DoorStatusSample {
        std::uint8_t door_id{5U};
        bool is_open{true};
    } src_sample;

    std::uint8_t cdr_buffer[64]{0};
    auto ser_res = serializer.Serialize(&src_sample, sizeof(src_sample), *type, cdr_buffer, sizeof(cdr_buffer));
    ASSERT_TRUE(ser_res.has_value());
    // CDR: 4 byte header + 1 byte door_id + 1 byte is_open + 2 bytes padding to 4-byte boundary = 8 bytes
    EXPECT_EQ(ser_res.value(), 8U);

    // Verify CDR header: 0x00, 0x01, 0x00, 0x00 (or options with padding)
    EXPECT_EQ(cdr_buffer[0], 0x00);
    EXPECT_EQ(cdr_buffer[1], 0x01);
    EXPECT_EQ(cdr_buffer[2], 0x00);

    // Payload: door_id = 5, is_open = 1
    EXPECT_EQ(cdr_buffer[4], 5U);
    EXPECT_EQ(cdr_buffer[5], 1U);

    // Deserialize into destination
    DoorStatusSample dest_sample{};
    auto deser_res = serializer.Deserialize(
        service::ByteView{cdr_buffer, ser_res.value()}, *type, &dest_sample, sizeof(dest_sample));
    ASSERT_TRUE(deser_res.has_value());
    EXPECT_EQ(dest_sample.door_id, 5U);
    EXPECT_EQ(dest_sample.is_open, true);
}

TEST(DynamicSerializerIntegrationTest, SerializeAndDeserializeWithPadding) {
    TypeCompiler compiler;
    TypeRegistry registry;

    score::json::JsonParser parser;
    auto parse_res = parser.FromBuffer(R"([
        {"name": "id", "kind": "uint8"},
        {"name": "speed", "kind": "uint32"}
    ])");
    ASSERT_TRUE(parse_res.has_value());

    score::json::Object def_obj;
    def_obj.emplace("typeDefinition", std::move(parse_res).value());

    auto compile_res = compiler.Compile(def_obj, "VehicleSpeed", "com::example::VehicleSpeed",
                                        DataRepresentation::kXcdr1, registry);
    ASSERT_TRUE(compile_res.has_value());
    const auto* type = compile_res.value().get();

    DynamicSerializer serializer{};

    struct alignas(4) VehicleSpeedSample {
        std::uint8_t id{42U};
        std::uint8_t pad[3]{0};
        std::uint32_t speed{120U};
    } src_sample;
    src_sample.id = 42U;
    src_sample.speed = 120U;

    std::uint8_t cdr_buffer[64]{0};
    auto ser_res = serializer.Serialize(&src_sample, sizeof(src_sample), *type, cdr_buffer, sizeof(cdr_buffer));
    ASSERT_TRUE(ser_res.has_value());
    // CDR: offset 4 (header) + 1 (id) + 3 (pad) + 4 (speed) = 12 bytes
    EXPECT_EQ(ser_res.value(), 12U);

    VehicleSpeedSample dest_sample{};
    auto deser_res = serializer.Deserialize(
        service::ByteView{cdr_buffer, ser_res.value()}, *type, &dest_sample, sizeof(dest_sample));
    ASSERT_TRUE(deser_res.has_value());
    EXPECT_EQ(dest_sample.id, 42U);
    EXPECT_EQ(dest_sample.speed, 120U);
}

TEST(DynamicSerializerIntegrationTest, RejectInvalidEncapsulation) {
    TypeCompiler compiler;
    TypeRegistry registry;

    score::json::JsonParser parser;
    auto parse_res = parser.FromBuffer(R"([{"name": "v", "kind": "uint8"}])");
    ASSERT_TRUE(parse_res.has_value());

    score::json::Object def_obj;
    def_obj.emplace("typeDefinition", std::move(parse_res).value());

    auto compile_res = compiler.Compile(def_obj, "V", "com::V", DataRepresentation::kXcdr1, registry);
    ASSERT_TRUE(compile_res.has_value());
    const auto* type = compile_res.value().get();

    DynamicSerializer serializer{};

    // Corrupted encapsulation header: identifier byte is 0xFF instead of 0x01
    std::uint8_t bad_cdr[8]{0x00, 0xFF, 0x00, 0x00, 0x10, 0x00, 0x00, 0x00};
    std::uint8_t dest = 0;
    auto res = serializer.Deserialize(service::ByteView{bad_cdr, 8}, *type, &dest, 1);
    EXPECT_FALSE(res.has_value());
    EXPECT_EQ(res.error(), ::dds::DdsGwError::BadParameter);
}

} // namespace dds_gateway::dds::test
