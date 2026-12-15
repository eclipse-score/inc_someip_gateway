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

#include <cstdint>
#include <vector>

#include "score/dds_gateway/include/ddsd/admin/AdminTopicCodec.h"

namespace dds_gateway::ddsd::admin::test {

// =========================================================================
// TEST CASES: EncodeAdminTopicSample / DecodeAdminTopicSample round trip
// =========================================================================

TEST(AdminTopicCodecTest, RoundTrip_PreservesAllFields) {
    AdminTopicSample sample;
    sample.key = AdminTopicKey{7, 8002, 3};
    sample.guid = "participant-guid-abc123";
    sample.state = AvailabilityState::kAvailable;
    sample.epoch = 42;

    auto encode_result = EncodeAdminTopicSample(sample);
    ASSERT_TRUE(encode_result.has_value());

    auto decode_result = DecodeAdminTopicSample(encode_result.value().data(), encode_result.value().size());
    ASSERT_TRUE(decode_result.has_value());

    const AdminTopicSample& decoded = decode_result.value();
    EXPECT_EQ(decoded.key, sample.key);
    EXPECT_EQ(decoded.guid, sample.guid);
    EXPECT_EQ(decoded.state, sample.state);
    EXPECT_EQ(decoded.epoch, sample.epoch);
}

TEST(AdminTopicCodecTest, RoundTrip_UnavailableState_PreservesCorrectly) {
    AdminTopicSample sample;
    sample.key = AdminTopicKey{1, 2, 3};
    sample.guid = "g";
    sample.state = AvailabilityState::kUnavailable;
    sample.epoch = 0;

    auto encode_result = EncodeAdminTopicSample(sample);
    ASSERT_TRUE(encode_result.has_value());

    auto decode_result = DecodeAdminTopicSample(encode_result.value().data(), encode_result.value().size());
    ASSERT_TRUE(decode_result.has_value());
    EXPECT_EQ(decode_result.value().state, AvailabilityState::kUnavailable);
}

TEST(AdminTopicCodecTest, RoundTrip_EmptyGuid_Succeeds) {
    AdminTopicSample sample;
    sample.key = AdminTopicKey{1, 2, 3};
    sample.guid = "";
    sample.state = AvailabilityState::kAvailable;
    sample.epoch = 5;

    auto encode_result = EncodeAdminTopicSample(sample);
    ASSERT_TRUE(encode_result.has_value());

    auto decode_result = DecodeAdminTopicSample(encode_result.value().data(), encode_result.value().size());
    ASSERT_TRUE(decode_result.has_value());
    EXPECT_TRUE(decode_result.value().guid.empty());
}

TEST(AdminTopicCodecTest, RoundTrip_GuidAtMaxLengthBoundary_Succeeds) {
    // AdminTopicSchema.h documents guid maxLength: 64. Encode rejects
    // guid.size() >= 64, so 63 chars is the largest that must succeed.
    AdminTopicSample sample;
    sample.key = AdminTopicKey{1, 2, 3};
    sample.guid = std::string(63, 'x');
    sample.state = AvailabilityState::kAvailable;
    sample.epoch = 1;

    auto encode_result = EncodeAdminTopicSample(sample);
    ASSERT_TRUE(encode_result.has_value());

    auto decode_result = DecodeAdminTopicSample(encode_result.value().data(), encode_result.value().size());
    ASSERT_TRUE(decode_result.has_value());
    EXPECT_EQ(decode_result.value().guid, sample.guid);
}

// =========================================================================
// TEST CASES: EncodeAdminTopicSample error handling
// =========================================================================

TEST(AdminTopicCodecTest, Encode_GuidAtMaxLength_IsRejected) {
    AdminTopicSample sample;
    sample.key = AdminTopicKey{1, 2, 3};
    sample.guid = std::string(64, 'x'); // >= kMaxGuidLength(64), must be rejected.
    sample.state = AvailabilityState::kAvailable;
    sample.epoch = 1;

    auto encode_result = EncodeAdminTopicSample(sample);
    EXPECT_FALSE(encode_result.has_value());
}

TEST(AdminTopicCodecTest, Encode_GuidWayOverMaxLength_IsRejected) {
    AdminTopicSample sample;
    sample.key = AdminTopicKey{1, 2, 3};
    sample.guid = std::string(200, 'x');
    sample.state = AvailabilityState::kAvailable;
    sample.epoch = 1;

    auto encode_result = EncodeAdminTopicSample(sample);
    EXPECT_FALSE(encode_result.has_value());
}

// =========================================================================
// TEST CASES: DecodeAdminTopicSample error handling
// =========================================================================

TEST(AdminTopicCodecTest, Decode_NullData_ReturnsError) {
    auto result = DecodeAdminTopicSample(nullptr, 10);
    EXPECT_FALSE(result.has_value());
}

TEST(AdminTopicCodecTest, Decode_SizeBelowMinimum_ReturnsError) {
    std::uint8_t buf[3] = {0, 0, 0};
    auto result = DecodeAdminTopicSample(buf, sizeof(buf));
    EXPECT_FALSE(result.has_value());
}

TEST(AdminTopicCodecTest, Decode_ZeroSize_ReturnsError) {
    std::uint8_t buf[1] = {0};
    auto result = DecodeAdminTopicSample(buf, 0);
    EXPECT_FALSE(result.has_value());
}

TEST(AdminTopicCodecTest, Decode_TruncatedValidBuffer_ReturnsError) {
    AdminTopicSample sample;
    sample.key = AdminTopicKey{1, 2, 3};
    sample.guid = "abc";
    sample.state = AvailabilityState::kAvailable;
    sample.epoch = 99;

    auto encode_result = EncodeAdminTopicSample(sample);
    ASSERT_TRUE(encode_result.has_value());
    const auto& full_buf = encode_result.value();
    ASSERT_GT(full_buf.size(), 1U);

    // Chop off the last byte -- the epoch field can no longer be read in
    // full, so decode must fail rather than silently return a truncated
    // value.
    auto result = DecodeAdminTopicSample(full_buf.data(), full_buf.size() - 1);
    EXPECT_FALSE(result.has_value());
}

TEST(AdminTopicCodecTest, Decode_CorruptedGuidLengthExceedingMax_ReturnsError) {
    AdminTopicSample sample;
    sample.key = AdminTopicKey{1, 2, 3};
    sample.guid = "abc";
    sample.state = AvailabilityState::kAvailable;
    sample.epoch = 1;

    auto encode_result = EncodeAdminTopicSample(sample);
    ASSERT_TRUE(encode_result.has_value());
    auto buf = encode_result.value();

    // Layout (see AdminTopicCodec.cpp): 4-byte CDR header, then
    // provider_id/service_id/instance_id (uint16 each, 2-byte aligned, no
    // padding needed since offset stays even) occupy bytes [4,10), then the
    // guid length (uint32, 4-byte aligned) starts at AlignUp(10, 4) == 12.
    // Corrupt those 4 bytes to an out-of-range length.
    ASSERT_GE(buf.size(), 16U);
    buf[12] = 0xFF;
    buf[13] = 0xFF;
    buf[14] = 0xFF;
    buf[15] = 0xFF;

    auto result = DecodeAdminTopicSample(buf.data(), buf.size());
    EXPECT_FALSE(result.has_value());
}

TEST(AdminTopicCodecTest, Decode_CorruptedGuidLengthZero_ReturnsError) {
    AdminTopicSample sample;
    sample.key = AdminTopicKey{1, 2, 3};
    sample.guid = "abc";
    sample.state = AvailabilityState::kAvailable;
    sample.epoch = 1;

    auto encode_result = EncodeAdminTopicSample(sample);
    ASSERT_TRUE(encode_result.has_value());
    auto buf = encode_result.value();

    ASSERT_GE(buf.size(), 16U);
    buf[12] = 0x00;
    buf[13] = 0x00;
    buf[14] = 0x00;
    buf[15] = 0x00;

    // guid_len == 0 is explicitly rejected (a valid CDR string always
    // includes at least the null terminator, so length 0 is malformed).
    auto result = DecodeAdminTopicSample(buf.data(), buf.size());
    EXPECT_FALSE(result.has_value());
}

} // namespace dds_gateway::ddsd::admin::test
