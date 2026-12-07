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

#include "score/dds_gateway/include/types/TypeCompiler.h"
#include "score/dds_gateway/include/types/TypeRegistry.h"
#include "score/dds_gateway/include/gatewayd/serialization/DynamicSerializer.h"

#include "score/json/json_parser.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace dds_gateway::dds::test {

// Actual mw::com DoorStatus struct as defined in AUTOSAR models
struct DoorStatus {
    std::uint8_t door_id;
    bool is_open;
};

// Test struct with mixed types to verify compiler padding calculation
struct MixedStatus {
    std::uint8_t flag;
    std::uint32_t counter;
    std::uint16_t sensor;
};

class NativeAbiTest : public ::testing::Test {
protected:
    TypeCompiler compiler_{};
    TypeRegistry registry_{};
    DynamicSerializer serializer_{};
};

TEST_F(NativeAbiTest, DoorStatusNativeAbiMatchesTypeCompiler) {
    const auto any_res = score::json::JsonParser().FromBuffer(R"({
        "typeDefinition": [
            { "name": "door_id", "kind": "uint8" },
            { "name": "is_open", "kind": "bool" }
        ]
    })");
    ASSERT_TRUE(any_res.has_value());
    const auto obj = any_res.value().As<score::json::Object>();
    ASSERT_TRUE(obj.has_value());

    auto result = compiler_.Compile(obj.value().get(), "DoorStatusType", "DoorStatus", DataRepresentation::kXcdr1, registry_);
    ASSERT_TRUE(result.has_value());
    const auto& dynamic = *result.value();

    // 3. Compare offsetof, sizeof, alignof against compiled values
    using ActualDoorStatus = DoorStatus;

    EXPECT_EQ(dynamic.Alignment(), alignof(ActualDoorStatus));
    EXPECT_EQ(dynamic.SizeBounds().native_bytes, sizeof(ActualDoorStatus));

    const auto& compiled_members = dynamic.Members();
    ASSERT_EQ(compiled_members.size(), 2U);

    // door_id
    EXPECT_EQ(compiled_members[0].name, "door_id");
    EXPECT_EQ(compiled_members[0].native_offset, offsetof(ActualDoorStatus, door_id));
    EXPECT_EQ(compiled_members[0].native_size, sizeof(ActualDoorStatus::door_id));

    // is_open
    EXPECT_EQ(compiled_members[1].name, "is_open");
    EXPECT_EQ(compiled_members[1].native_offset, offsetof(ActualDoorStatus, is_open));
    EXPECT_EQ(compiled_members[1].native_size, sizeof(ActualDoorStatus::is_open));
}

TEST_F(NativeAbiTest, MixedStructPaddingMatchesCompilerAbi) {
    const auto any_res = score::json::JsonParser().FromBuffer(R"({
        "typeDefinition": [
            { "name": "flag", "kind": "uint8" },
            { "name": "counter", "kind": "uint32" },
            { "name": "sensor", "kind": "uint16" }
        ]
    })");
    ASSERT_TRUE(any_res.has_value());
    const auto obj = any_res.value().As<score::json::Object>();
    ASSERT_TRUE(obj.has_value());

    auto result = compiler_.Compile(obj.value().get(), "MixedStatusType", "MixedStatus", DataRepresentation::kXcdr1, registry_);
    ASSERT_TRUE(result.has_value());
    const auto& dynamic = *result.value();

    // In GCC/Clang:
    // flag at offset 0 (1 byte) + 3 bytes padding
    // counter at offset 4 (4 bytes)
    // sensor at offset 8 (2 bytes) + 2 bytes padding to align struct to 4 bytes
    // Total sizeof = 12, alignof = 4
    EXPECT_EQ(dynamic.Alignment(), alignof(MixedStatus));
    EXPECT_EQ(dynamic.SizeBounds().native_bytes, sizeof(MixedStatus));

    const auto& compiled_members = dynamic.Members();
    ASSERT_EQ(compiled_members.size(), 3U);

    EXPECT_EQ(compiled_members[0].native_offset, offsetof(MixedStatus, flag));
    EXPECT_EQ(compiled_members[1].native_offset, offsetof(MixedStatus, counter));
    EXPECT_EQ(compiled_members[2].native_offset, offsetof(MixedStatus, sensor));
}

TEST_F(NativeAbiTest, SerializeAndDeserializeRoundTrip) {
    const auto any_res = score::json::JsonParser().FromBuffer(R"({
        "typeDefinition": [
            { "name": "flag", "kind": "uint8" },
            { "name": "counter", "kind": "uint32" },
            { "name": "sensor", "kind": "uint16" }
        ]
    })");
    ASSERT_TRUE(any_res.has_value());
    const auto obj = any_res.value().As<score::json::Object>();
    ASSERT_TRUE(obj.has_value());

    auto result = compiler_.Compile(obj.value().get(), "MixedStatusType", "MixedStatus", DataRepresentation::kXcdr1, registry_);
    ASSERT_TRUE(result.has_value());
    const auto& dynamic = *result.value();

    // Sample data
    MixedStatus input{};
    input.flag = 0xAB;
    input.counter = 0x12345678;
    input.sensor = 0xC0DE;

    // Serialize
    std::vector<std::uint8_t> buffer(64, 0);
    auto ser_res = serializer_.Serialize(&input, sizeof(input), dynamic, buffer.data(), buffer.size());
    if (!ser_res.has_value()) {
        FAIL() << "Serialize failed: " << ser_res.error().Message();
    }
    const std::size_t written = ser_res.value();
    EXPECT_GE(written, 16U); // 4 header + 12 body (aligned to 4)

    // Deserialize into clean struct
    MixedStatus output{};
    service::ByteView cdr{buffer.data(), written};
    auto des_res = serializer_.Deserialize(cdr, dynamic, &output, sizeof(output));
    if (!des_res.has_value()) {
        FAIL() << "Deserialize failed: " << des_res.error().Message();
    }

    EXPECT_EQ(output.flag, input.flag);
    EXPECT_EQ(output.counter, input.counter);
    EXPECT_EQ(output.sensor, input.sensor);
}

TEST_F(NativeAbiTest, DeserializerAcceptsCycloneDdsTrailingPadding) {
    const auto any_res = score::json::JsonParser().FromBuffer(R"({
        "typeDefinition": [
            { "name": "val", "kind": "uint8" }
        ]
    })");
    ASSERT_TRUE(any_res.has_value());
    const auto obj = any_res.value().As<score::json::Object>();
    ASSERT_TRUE(obj.has_value());

    auto result = compiler_.Compile(obj.value().get(), "SingleByteType", "SingleByte", DataRepresentation::kXcdr1, registry_);
    ASSERT_TRUE(result.has_value());
    const auto& dynamic = *result.value();

    // Exact 8-byte payload returned by Cyclone DDS in our empirical test:
    // [00 01 00 03 88 00 00 00]
    const std::uint8_t cyclonedds_raw[8] = {0x00, 0x01, 0x00, 0x03, 0x88, 0x00, 0x00, 0x00};

    std::uint8_t out_val = 0;
    service::ByteView cdr{cyclonedds_raw, 8U};
    auto des_res = serializer_.Deserialize(cdr, dynamic, &out_val, sizeof(out_val));
    if (!des_res.has_value()) {
        FAIL() << "Deserialize failed: " << des_res.error().Message();
    }
    EXPECT_EQ(out_val, 0x88);
}

} // namespace dds_gateway::dds::test
