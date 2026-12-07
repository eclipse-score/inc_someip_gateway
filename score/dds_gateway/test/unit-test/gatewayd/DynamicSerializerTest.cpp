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

#include "score/dds_gateway/include/gatewayd/serialization/DynamicSerializer.h"
#include "score/dds_gateway/include/types/DynamicType.h"
#include "score/dds_gateway/include/error/DdsGwError.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace dds_gateway::dds {

class DynamicSerializerTest : public ::testing::Test {
protected:
    DynamicSerializer serializer_{};
};

// -----------------------------------------------------------------------------
// Serialization Tests
// -----------------------------------------------------------------------------

TEST_F(DynamicSerializerTest, SerializePrimitiveUint32) {
    std::vector<DynamicMember> members;
    DynamicMember m{};
    m.name = "speed";
    m.member_id = 0;
    m.kind = DataTypeKind::kUint32;
    m.native_offset = 0;
    m.native_size = 4;
    m.xcdr1.alignment = 4;
    m.xcdr1.max_encoded_size = 4;
    members.push_back(std::move(m));

    TypeSizeBounds bounds{};
    bounds.native_bytes = 4;
    bounds.max_xcdr1_bytes = 8;
    bounds.supports_xcdr1 = true;

    DynamicType type(
        "SpeedType", "SpeedType", "dds::Speed",
        DataRepresentation::kXcdr1, 4,
        std::move(members), bounds);

    struct SpeedSample {
        std::uint32_t speed{120U};
    } sample;

    std::array<std::uint8_t, 64> buffer{};
    auto result = serializer_.Serialize(&sample, sizeof(sample), type, buffer.data(), buffer.size());

    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(result.value(), 8U); // 4 bytes header + 4 bytes uint32

    // Verify Little-Endian XCDR1 Header: {0x00, 0x01, 0x00, 0x00}
    EXPECT_EQ(buffer[0], 0x00);
    EXPECT_EQ(buffer[1], 0x01);
    EXPECT_EQ(buffer[2], 0x00);
    EXPECT_EQ(buffer[3], 0x00);

    // Verify Payload value
    std::uint32_t serialized_val = 0;
    std::memcpy(&serialized_val, &buffer[4], sizeof(std::uint32_t));
    EXPECT_EQ(serialized_val, 120U);
}

TEST_F(DynamicSerializerTest, SerializeMixedPrimitivesWithAlignment) {
    std::vector<DynamicMember> members;
    {
        DynamicMember m{};
        m.name = "flag";
        m.member_id = 0;
        m.kind = DataTypeKind::kBool;
        m.native_offset = 0;
        m.native_size = 1;
        m.xcdr1.alignment = 1;
        m.xcdr1.max_encoded_size = 1;
        members.push_back(std::move(m));
    }
    {
        DynamicMember m{};
        m.name = "id";
        m.member_id = 1;
        m.kind = DataTypeKind::kUint16;
        m.native_offset = 2;
        m.native_size = 2;
        m.xcdr1.alignment = 2;
        m.xcdr1.max_encoded_size = 2;
        members.push_back(std::move(m));
    }
    {
        DynamicMember m{};
        m.name = "count";
        m.member_id = 2;
        m.kind = DataTypeKind::kUint32;
        m.native_offset = 4;
        m.native_size = 4;
        m.xcdr1.alignment = 4;
        m.xcdr1.max_encoded_size = 4;
        members.push_back(std::move(m));
    }

    TypeSizeBounds bounds{};
    bounds.native_bytes = 8;
    bounds.max_xcdr1_bytes = 12;
    bounds.supports_xcdr1 = true;

    DynamicType type(
        "MixedType", "MixedType", "dds::Mixed",
        DataRepresentation::kXcdr1, 4,
        std::move(members), bounds);

    struct MixedSample {
        bool flag{true};
        std::uint8_t pad{0};
        std::uint16_t id{42U};
        std::uint32_t count{1000U};
    } sample;

    std::array<std::uint8_t, 64> buffer{};
    auto result = serializer_.Serialize(&sample, sizeof(sample), type, buffer.data(), buffer.size());

    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(result.value(), 12U);

    EXPECT_EQ(buffer[4], 0x01); // bool true
    EXPECT_EQ(buffer[5], 0x00); // zeroed padding

    std::uint16_t out_id = 0;
    std::memcpy(&out_id, &buffer[6], sizeof(std::uint16_t));
    EXPECT_EQ(out_id, 42U);

    std::uint32_t out_count = 0;
    std::memcpy(&out_count, &buffer[8], sizeof(std::uint32_t));
    EXPECT_EQ(out_count, 1000U);
}

TEST_F(DynamicSerializerTest, SerializeStringWithLengthPrefix) {
    std::vector<DynamicMember> members;
    DynamicMember m{};
    m.name = "message";
    m.member_id = 0;
    m.kind = DataTypeKind::kString;
    m.max_length = 31;
    m.native_offset = 0;
    m.native_size = 32;
    m.xcdr1.alignment = 4;
    m.xcdr1.max_encoded_size = 36;
    members.push_back(std::move(m));

    TypeSizeBounds bounds{};
    bounds.native_bytes = 32;
    bounds.max_xcdr1_bytes = 40;
    bounds.supports_xcdr1 = true;

    DynamicType type(
        "StringType", "StringType", "dds::String",
        DataRepresentation::kXcdr1, 4,
        std::move(members), bounds);

    struct StringSample {
        char text[32]{"Hello DDS"};
    } sample;

    std::array<std::uint8_t, 128> buffer{};
    auto result = serializer_.Serialize(&sample, sizeof(sample), type, buffer.data(), buffer.size());

    ASSERT_TRUE(result.has_value());
    // "Hello DDS" is 9 chars + 1 null terminator = 10 bytes
    // CDR: 4 bytes header + 4 bytes length prefix + 10 bytes string content + 2 bytes padding to 4-byte boundary = 20 bytes
    EXPECT_EQ(result.value(), 20U);

    std::uint32_t length_prefix = 0;
    std::memcpy(&length_prefix, &buffer[4], sizeof(std::uint32_t));
    EXPECT_EQ(length_prefix, 10U);

    EXPECT_STREQ(reinterpret_cast<const char*>(&buffer[8]), "Hello DDS");
    EXPECT_EQ(buffer[3], 0U);
}

TEST_F(DynamicSerializerTest, SerializeXcdr2ReturnsUnsupported) {
    std::vector<DynamicMember> members;
    DynamicMember m{};
    m.name = "val";
    m.member_id = 0;
    m.kind = DataTypeKind::kUint8;
    m.native_offset = 0;
    m.native_size = 1;
    m.xcdr2.alignment = 1;
    members.push_back(std::move(m));

    TypeSizeBounds bounds{};
    bounds.native_bytes = 1;
    bounds.max_xcdr2_bytes = 8;
    bounds.supports_xcdr2 = true;

    DynamicType type(
        "Xcdr2Type", "Xcdr2Type", "dds::Xcdr2",
        DataRepresentation::kXcdr2, 1,
        std::move(members), bounds);

    std::uint8_t val = 77;
    std::array<std::uint8_t, 16> buffer{};
    auto result = serializer_.Serialize(&val, sizeof(val), type, buffer.data(), buffer.size());

    EXPECT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ::dds::DdsGwError::Unsupported);
}

TEST_F(DynamicSerializerTest, SerializePrimitiveUint64AlignsAtPayloadOrigin) {
    std::vector<DynamicMember> members;
    DynamicMember m{};
    m.name = "timestamp";
    m.member_id = 0;
    m.kind = DataTypeKind::kUint64;
    m.native_offset = 0;
    m.native_size = 8;
    m.xcdr1.alignment = 8;
    m.xcdr1.max_encoded_size = 8;
    members.push_back(std::move(m));

    TypeSizeBounds bounds{};
    bounds.native_bytes = 8;
    bounds.max_xcdr1_bytes = 12;
    bounds.supports_xcdr1 = true;

    DynamicType type(
        "TimestampType", "TimestampType", "dds::Timestamp",
        DataRepresentation::kXcdr1, 8,
        std::move(members), bounds);

    struct TimestampSample {
        std::uint64_t timestamp{0x0102030405060708ULL};
    } sample;

    std::array<std::uint8_t, 64> buffer{};
    auto result = serializer_.Serialize(&sample, sizeof(sample), type, buffer.data(), buffer.size());

    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(result.value(), 12U);

    std::uint64_t serialized_val = 0;
    std::memcpy(&serialized_val, &buffer[4], sizeof(std::uint64_t));
    EXPECT_EQ(serialized_val, 0x0102030405060708ULL);
}

TEST_F(DynamicSerializerTest, SerializeStringWithoutNullTerminatorReturnsBadParameter) {
    std::vector<DynamicMember> members;
    DynamicMember m{};
    m.name = "code";
    m.member_id = 0;
    m.kind = DataTypeKind::kString;
    m.max_length = 3;
    m.native_offset = 0;
    m.native_size = 4;
    m.xcdr1.alignment = 4;
    m.xcdr1.max_encoded_size = 8;
    members.push_back(std::move(m));

    TypeSizeBounds bounds{};
    bounds.native_bytes = 4;
    bounds.max_xcdr1_bytes = 12;
    bounds.supports_xcdr1 = true;

    DynamicType type(
        "CodeType", "CodeType", "dds::Code",
        DataRepresentation::kXcdr1, 4,
        std::move(members), bounds);

    // Native buffer of 4 bytes containing 'A','B','C','D' without null terminator
    struct CodeSample {
        char code[4]{'A', 'B', 'C', 'D'};
    } sample;

    std::array<std::uint8_t, 64> buffer{};
    auto result = serializer_.Serialize(&sample, sizeof(sample), type, buffer.data(), buffer.size());

    // Strict validation must reject missing null terminator with BadParameter
    EXPECT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ::dds::DdsGwError::BadParameter);
}

TEST_F(DynamicSerializerTest, SerializeCapacityTooSmallReturnsOutOfResources) {
    std::vector<DynamicMember> members;
    DynamicMember m{};
    m.name = "val";
    m.member_id = 0;
    m.kind = DataTypeKind::kUint32;
    m.native_offset = 0;
    m.native_size = 4;
    m.xcdr1.alignment = 4;
    m.xcdr1.max_encoded_size = 4;
    members.push_back(std::move(m));

    TypeSizeBounds bounds{};
    bounds.native_bytes = 4;
    bounds.max_xcdr1_bytes = 8;
    bounds.supports_xcdr1 = true;

    DynamicType type(
        "Type", "Type", "dds::Type",
        DataRepresentation::kXcdr1, 4,
        std::move(members), bounds);

    std::uint32_t val = 123;
    std::array<std::uint8_t, 6> small_buffer{}; // Needs 8 bytes, only 6 available
    auto result = serializer_.Serialize(&val, sizeof(val), type, small_buffer.data(), small_buffer.size());

    EXPECT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ::dds::DdsGwError::OutOfResources);
}

TEST_F(DynamicSerializerTest, SerializeNullArgumentsReturnNullPointerArgument) {
    TypeSizeBounds bounds{};
    DynamicType type("T", "T", "dds::T", DataRepresentation::kXcdr1, 1, {}, bounds);

    std::array<std::uint8_t, 16> buf{};
    auto res1 = serializer_.Serialize(nullptr, 4, type, buf.data(), buf.size());
    EXPECT_FALSE(res1.has_value());
    EXPECT_EQ(res1.error(), ::dds::DdsGwError::NullPointerArgument);

    std::uint32_t val = 1;
    auto res2 = serializer_.Serialize(&val, sizeof(val), type, nullptr, buf.size());
    EXPECT_FALSE(res2.has_value());
    EXPECT_EQ(res2.error(), ::dds::DdsGwError::NullPointerArgument);
}

// -----------------------------------------------------------------------------
// Deserialization & Round-Trip Tests
// -----------------------------------------------------------------------------

TEST_F(DynamicSerializerTest, DeserializeRoundTripMixedPrimitives) {
    std::vector<DynamicMember> members;
    {
        DynamicMember m{};
        m.name = "flag";
        m.member_id = 0;
        m.kind = DataTypeKind::kBool;
        m.native_offset = 0;
        m.native_size = 1;
        m.xcdr1.alignment = 1;
        m.xcdr1.max_encoded_size = 1;
        members.push_back(std::move(m));
    }
    {
        DynamicMember m{};
        m.name = "id";
        m.member_id = 1;
        m.kind = DataTypeKind::kUint16;
        m.native_offset = 2;
        m.native_size = 2;
        m.xcdr1.alignment = 2;
        m.xcdr1.max_encoded_size = 2;
        members.push_back(std::move(m));
    }
    {
        DynamicMember m{};
        m.name = "count";
        m.member_id = 2;
        m.kind = DataTypeKind::kUint32;
        m.native_offset = 4;
        m.native_size = 4;
        m.xcdr1.alignment = 4;
        m.xcdr1.max_encoded_size = 4;
        members.push_back(std::move(m));
    }

    TypeSizeBounds bounds{};
    bounds.native_bytes = 8;
    bounds.max_xcdr1_bytes = 12;
    bounds.supports_xcdr1 = true;

    DynamicType type(
        "MixedType", "MixedType", "dds::Mixed",
        DataRepresentation::kXcdr1, 4,
        std::move(members), bounds);

    struct MixedSample {
        bool flag{true};
        std::uint8_t pad{0};
        std::uint16_t id{0x1234};
        std::uint32_t count{0xAABBCCDD};
    } original, decoded{};

    std::array<std::uint8_t, 64> buffer{};
    auto ser_res = serializer_.Serialize(&original, sizeof(original), type, buffer.data(), buffer.size());
    ASSERT_TRUE(ser_res.has_value());

    service::ByteView cdr{buffer.data(), ser_res.value()};
    auto deser_res = serializer_.Deserialize(cdr, type, &decoded, sizeof(decoded));
    ASSERT_TRUE(deser_res.has_value());

    EXPECT_EQ(decoded.flag, original.flag);
    EXPECT_EQ(decoded.id, original.id);
    EXPECT_EQ(decoded.count, original.count);
}

TEST_F(DynamicSerializerTest, DeserializeAcceptsCycloneDdsTrailingZeroPadding) {
    std::vector<DynamicMember> members;
    DynamicMember m{};
    m.name = "door_id";
    m.member_id = 0;
    m.kind = DataTypeKind::kUint8;
    m.native_offset = 0;
    m.native_size = 1;
    m.xcdr1.alignment = 1;
    m.xcdr1.max_encoded_size = 1;
    members.push_back(std::move(m));

    TypeSizeBounds bounds{};
    bounds.native_bytes = 1;
    bounds.max_xcdr1_bytes = 8; // 4 header + 4 aligned body
    bounds.supports_xcdr1 = true;

    DynamicType type(
        "DoorType", "DoorType", "dds::Door",
        DataRepresentation::kXcdr1, 1,
        std::move(members), bounds);

    // Exact bytes returned by CycloneDDS ddsi_serdata_to_ser_ref for uint8(0x88):
    // Header: 00 01 (LE), 00 03 (3 padding bytes)
    // Payload: 88
    // Trailing padding: 00 00 00
    const std::uint8_t cyclone_bytes[8] = {0x00, 0x01, 0x00, 0x03, 0x88, 0x00, 0x00, 0x00};

    std::uint8_t decoded_val = 0;
    service::ByteView cdr{cyclone_bytes, sizeof(cyclone_bytes)};
    auto deser_res = serializer_.Deserialize(cdr, type, &decoded_val, sizeof(decoded_val));

    ASSERT_TRUE(deser_res.has_value());
    EXPECT_EQ(decoded_val, 0x88);
}

TEST_F(DynamicSerializerTest, DeserializeRejectsNonZeroTrailingPadding) {
    std::vector<DynamicMember> members;
    DynamicMember m{};
    m.name = "door_id";
    m.member_id = 0;
    m.kind = DataTypeKind::kUint8;
    m.native_offset = 0;
    m.native_size = 1;
    m.xcdr1.alignment = 1;
    m.xcdr1.max_encoded_size = 1;
    members.push_back(std::move(m));

    TypeSizeBounds bounds{};
    bounds.native_bytes = 1;
    bounds.max_xcdr1_bytes = 8;
    bounds.supports_xcdr1 = true;

    DynamicType type(
        "DoorType", "DoorType", "dds::Door",
        DataRepresentation::kXcdr1, 1,
        std::move(members), bounds);

    // Trailing padding has non-zero byte (0xFF) -> Must reject as corrupt!
    const std::uint8_t corrupt_bytes[8] = {0x00, 0x01, 0x00, 0x03, 0x88, 0x00, 0xFF, 0x00};

    std::uint8_t decoded_val = 0;
    service::ByteView cdr{corrupt_bytes, sizeof(corrupt_bytes)};
    auto deser_res = serializer_.Deserialize(cdr, type, &decoded_val, sizeof(decoded_val));

    EXPECT_FALSE(deser_res.has_value());
    EXPECT_EQ(deser_res.error(), ::dds::DdsGwError::BadParameter);
}

TEST_F(DynamicSerializerTest, DeserializeRejectsInvalidBooleanByte) {
    std::vector<DynamicMember> members;
    DynamicMember m{};
    m.name = "flag";
    m.member_id = 0;
    m.kind = DataTypeKind::kBool;
    m.native_offset = 0;
    m.native_size = 1;
    m.xcdr1.alignment = 1;
    m.xcdr1.max_encoded_size = 1;
    members.push_back(std::move(m));

    TypeSizeBounds bounds{};
    bounds.native_bytes = 1;
    bounds.max_xcdr1_bytes = 8;
    bounds.supports_xcdr1 = true;

    DynamicType type(
        "BoolType", "BoolType", "dds::Bool",
        DataRepresentation::kXcdr1, 1,
        std::move(members), bounds);

    // Boolean byte has value 2 (must be 0 or 1) -> Must reject!
    const std::uint8_t invalid_bool[8] = {0x00, 0x01, 0x00, 0x03, 0x02, 0x00, 0x00, 0x00};

    bool decoded_flag = false;
    service::ByteView cdr{invalid_bool, sizeof(invalid_bool)};
    auto deser_res = serializer_.Deserialize(cdr, type, &decoded_flag, sizeof(decoded_flag));

    EXPECT_FALSE(deser_res.has_value());
    EXPECT_EQ(deser_res.error(), ::dds::DdsGwError::BadParameter);
}

} // namespace dds_gateway::dds
