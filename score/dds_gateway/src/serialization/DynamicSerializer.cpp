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
#include "score/dds_gateway/include/gatewayd/serialization/DynamicSerializer.h"
#include "score/dds_gateway/include/types/DynamicType.h"
#include "score/dds_gateway/include/types/TypeHelpers.h"
#include "score/dds_gateway/include/error/DdsGwError.h"
#include "score/dds_gateway/include/types/CdrByteOrder.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>

namespace dds_gateway::dds {

namespace {

constexpr std::size_t kHeader = 4U;
constexpr std::size_t kLengthPrefix = 4U;

static_assert(
    sizeof(bool) == 1U,
    "Native bool ABI unsupported");

static_assert(
    sizeof(float) == 4U && sizeof(double) == 8U,
    "Native float ABI unsupported");

static_assert(
    std::numeric_limits<float>::is_iec559 &&
    std::numeric_limits<double>::is_iec559,
    "CDR requires IEEE 754 native floating-point representation");

std::size_t ScalarWidth(DataTypeKind kind) noexcept
{
    switch (kind) {
    case DataTypeKind::kBool:
    case DataTypeKind::kInt8:
    case DataTypeKind::kUint8:
        return 1U;

    case DataTypeKind::kInt16:
    case DataTypeKind::kUint16:
        return 2U;

    case DataTypeKind::kInt32:
    case DataTypeKind::kUint32:
    case DataTypeKind::kFloat32:
        return 4U;

    case DataTypeKind::kInt64:
    case DataTypeKind::kUint64:
    case DataTypeKind::kFloat64:
        return 8U;

    default:
        return 0U;
    }
}

// NEW:
// Validate final padding against the verified
// Cyclone DDS serialized-data contract.
//
// The complete CDR payload, including the
// encapsulation header, is 4-byte aligned.
//
// This implementation requires zero padding bytes.
// That requirement must match the deployed DDS path.
score::Result<void> ValidateTrailingPadding(
    const std::uint8_t* body,
    std::size_t consumed,
    std::size_t body_size)
{
    std::size_t padded_size = 0U;

    if (!CheckedAlign4(consumed, padded_size)) {
        return score::MakeUnexpected(
            ::dds::DdsGwError::BadParameter);
    }

    // Reject truncated samples or extra bytes.
    if (padded_size != body_size) {
        return score::MakeUnexpected(
            ::dds::DdsGwError::BadParameter);
    }

    // Padding must be zero under our gateway contract.
    for (std::size_t i = consumed; i < body_size; ++i) {
        if (body[i] != 0U) {
            return score::MakeUnexpected(
                ::dds::DdsGwError::BadParameter);
        }
    }

    return {};
}

// CHANGED:
// Validate complete sample first, then commit.
//
// The CDR source must remain immutable across
// both passes.
//
// The native destination is only modified after
// successful validation.
score::Result<void> DecodePass(
    service::ByteView cdr,
    const DynamicType& type,
    std::uint8_t* native,
    std::size_t native_capacity,
    bool wire_little,
    bool validate)
{
    const auto body_size = cdr.size - kHeader;
    const auto* body = cdr.data + kHeader;

    std::size_t cursor = 0U;

    for (const auto& member : type.Members()) {

        // Fixed native layout compiled at initialization.
        if (!Fits(
                member.native_offset,
                member.native_size,
                native_capacity)) {
            return score::MakeUnexpected(
                ::dds::DdsGwError::BadParameter);
        }

        // Dynamic CDR offset.
        std::size_t aligned = 0U;

        if (!CheckedAlign(
                cursor,
                member.xcdr1.alignment,
                aligned) ||
            aligned > body_size) {
            return score::MakeUnexpected(
                ::dds::DdsGwError::BadParameter);
        }

        cursor = aligned;

        if (member.kind == DataTypeKind::kString) {

            // Native contract:
            // char[max_length + 1], null-terminated.
            if (member.max_length == 0U ||
                member.native_size != member.max_length + 1U ||
                !Fits(cursor, kLengthPrefix, body_size)) {
                return score::MakeUnexpected(
                    ::dds::DdsGwError::BadParameter);
            }

            // XCDR1 string length includes '\0'.
            const std::uint32_t length =
                detail::ReadU32(
                    body + cursor,
                    wire_little);

            cursor += kLengthPrefix;

            // Validate actual received string length.
            if (length == 0U ||
                static_cast<std::size_t>(length) >
                    member.native_size ||
                !Fits(cursor, length, body_size) ||
                body[cursor + length - 1U] != 0U) {
                return score::MakeUnexpected(
                    ::dds::DdsGwError::BadParameter);
            }

            // Reject embedded NUL before the final NUL.
            if (validate &&
                length > 1U &&
                std::memchr(
                    body + cursor,
                    0U,
                    length - 1U) != nullptr) {
                return score::MakeUnexpected(
                    ::dds::DdsGwError::BadParameter);
            }

            if (!validate) {
                // Copy only actual received bytes.
                // Remaining native storage was zeroed
                // before the commit pass.
                std::memcpy(
                    native + member.native_offset,
                    body + cursor,
                    length);
            }

            // CHANGED? No:
            // CDR cursor already advances dynamically.
            cursor += length;

        } else {

            const auto width = ScalarWidth(member.kind);

            if (width == 0U ||
                member.native_size != width ||
                !Fits(cursor, width, body_size)) {
                return score::MakeUnexpected(
                    ::dds::DdsGwError::BadParameter);
            }

            if (validate &&
                member.kind == DataTypeKind::kBool &&
                body[cursor] > 1U) {
                return score::MakeUnexpected(
                    ::dds::DdsGwError::BadParameter);
            }

            if (!validate) {
                if (member.kind == DataTypeKind::kBool) {
                    const bool b = body[cursor] != 0U;

                    std::memcpy(
                        native + member.native_offset,
                        &b,
                        sizeof(b));
                } else {
                    detail::CopyScalar(
                        body + cursor,
                        native + member.native_offset,
                        width,
                        wire_little !=
                            detail::kHostLittleEndian);
                }
            }

            cursor += width;
        }
    }

    // CHANGED:
    // Previously cursor had to equal body_size.
    // Now final 4-byte padding is accepted,
    // but only in the exact expected amount.
    if (validate) {
        return ValidateTrailingPadding(
            body,
            cursor,
            body_size);
    }

    // The first pass already validated the padding.
    // Retain the structural size check in the commit pass.
    std::size_t padded_size = 0U;

    if (!CheckedAlign4(cursor, padded_size) ||
        padded_size != body_size) {
        return score::MakeUnexpected(
            ::dds::DdsGwError::BadParameter);
    }

    return {};
}

} // namespace

score::Result<std::size_t>
DynamicSerializer::Serialize(
    const void* native_sample,
    std::size_t native_capacity,
    const IDataType& type,
    std::uint8_t* destination,
    std::size_t destination_capacity) const
{
    if (native_sample == nullptr ||
        destination == nullptr) {
        return score::MakeUnexpected(
            ::dds::DdsGwError::NullPointerArgument);
    }

    const auto* dynamic =
        dynamic_cast<const DynamicType*>(&type);

    if (dynamic == nullptr) {
        return score::MakeUnexpected(
            ::dds::DdsGwError::DynamicTypeNotFound);
    }

    if (type.DefaultRepresentation() !=
            DataRepresentation::kXcdr1 ||
        !type.SizeBounds().supports_xcdr1) {
        return score::MakeUnexpected(
            ::dds::DdsGwError::Unsupported);
    }

    if (native_capacity <
        type.SizeBounds().native_bytes) {
        return score::MakeUnexpected(
            ::dds::DdsGwError::BadParameter);
    }

    if (destination_capacity < kHeader) {
        return score::MakeUnexpected(
            ::dds::DdsGwError::OutOfResources);
    }

    const bool little = detail::kHostLittleEndian;

    const auto* native =
        static_cast<const std::uint8_t*>(native_sample);

    const std::size_t body_capacity =
        destination_capacity - kHeader;

    auto* body = destination + kHeader;

    // XCDR1 encapsulation header.
    destination[0] = 0U;
    destination[1] = little ? 1U : 0U;
    destination[2] = 0U;
    destination[3] = 0U;

    std::size_t cursor = 0U;

    for (const auto& member : dynamic->Members()) {

        if (!Fits(
                member.native_offset,
                member.native_size,
                native_capacity)) {
            return score::MakeUnexpected(
                ::dds::DdsGwError::BadParameter);
        }

        std::size_t aligned = 0U;

        if (!CheckedAlign(
                cursor,
                member.xcdr1.alignment,
                aligned) ||
            aligned > body_capacity) {
            return score::MakeUnexpected(
                ::dds::DdsGwError::OutOfResources);
        }

        // Internal CDR alignment padding.
        if (aligned > cursor) {
            std::memset(
                body + cursor,
                0,
                aligned - cursor);
        }

        cursor = aligned;

        // Native offset is fixed.
        const auto* field =
            native + member.native_offset;

        if (member.kind == DataTypeKind::kString) {

            // Native string ABI remains unchanged.
            if (member.max_length == 0U ||
                member.native_size != member.max_length + 1U) {
                return score::MakeUnexpected(
                    ::dds::DdsGwError::BadParameter);
            }

            // Find actual NUL terminator.
            // Scan is bounded by native field capacity.
            const void* terminator =
                std::memchr(
                    field,
                    0U,
                    member.native_size);

            if (terminator == nullptr) {
                return score::MakeUnexpected(
                    ::dds::DdsGwError::BadParameter);
            }

            const std::size_t len =
                static_cast<const std::uint8_t*>(
                    terminator) - field;

            if (len > member.max_length) {
                return score::MakeUnexpected(
                    ::dds::DdsGwError::BadParameter);
            }

            // CDR string includes NUL terminator.
            std::size_t encoded = 0U;
            std::size_t field_size = 0U;

            if (!CheckedAdd(len, 1U, encoded) ||
                encoded >
                    std::numeric_limits<std::uint32_t>::max() ||
                !CheckedAdd(
                    kLengthPrefix,
                    encoded,
                    field_size) ||
                !Fits(
                    cursor,
                    field_size,
                    body_capacity)) {
                return score::MakeUnexpected(
                    ::dds::DdsGwError::OutOfResources);
            }

            detail::WriteU32(
                body + cursor,
                static_cast<std::uint32_t>(encoded),
                little);

            cursor += kLengthPrefix;

            // Copy only actual string content + '\0'.
            std::memcpy(
                body + cursor,
                field,
                encoded);

            // Dynamic CDR offset.
            cursor += encoded;

        } else {

            const auto width =
                ScalarWidth(member.kind);

            if (width == 0U ||
                width != member.native_size) {
                return score::MakeUnexpected(
                    ::dds::DdsGwError::Unsupported);
            }

            if (!Fits(cursor, width, body_capacity)) {
                return score::MakeUnexpected(
                    ::dds::DdsGwError::OutOfResources);
            }

            if (member.kind == DataTypeKind::kBool) {
                bool b = false;

                std::memcpy(
                    &b,
                    field,
                    sizeof(b));

                body[cursor] = b ? 1U : 0U;

            } else {
                detail::CopyScalar(
                    field,
                    body + cursor,
                    width,
                    false);
            }

            cursor += width;
        }
    }

    // NEW:
    // Add final padding to 4-byte boundary.
    std::size_t padded_body_size = 0U;

    if (!CheckedAlign4(cursor, padded_body_size)) {
        return score::MakeUnexpected(
            ::dds::DdsGwError::OutOfResources);
    }

    if (padded_body_size > body_capacity) {
        return score::MakeUnexpected(
            ::dds::DdsGwError::OutOfResources);
    }

    // Initialize all trailing padding bytes to zero.
    if (padded_body_size > cursor) {
        std::memset(
            body + cursor,
            0,
            padded_body_size - cursor);
    }

    std::size_t total = 0U;

    if (!CheckedAdd(
            kHeader,
            padded_body_size,
            total)) {
        return score::MakeUnexpected(
            ::dds::DdsGwError::OutOfResources);
    }

    if (total >
        type.SizeBounds().max_xcdr1_bytes) {
        return score::MakeUnexpected(
            ::dds::DdsGwError::BadParameter);
    }

    // Return actual padded serialized length,
    // not maximum configured capacity.
    return total;
}

score::Result<void>
DynamicSerializer::Deserialize(
    service::ByteView cdr,
    const IDataType& type,
    void* native_destination,
    std::size_t native_capacity) const
{
    if (cdr.data == nullptr ||
        native_destination == nullptr) {
        return score::MakeUnexpected(
            ::dds::DdsGwError::NullPointerArgument);
    }

    const auto* dynamic =
        dynamic_cast<const DynamicType*>(&type);

    if (dynamic == nullptr) {
        return score::MakeUnexpected(
            ::dds::DdsGwError::DynamicTypeNotFound);
    }

    if (type.DefaultRepresentation() !=
            DataRepresentation::kXcdr1 ||
        !type.SizeBounds().supports_xcdr1) {
        return score::MakeUnexpected(
            ::dds::DdsGwError::Unsupported);
    }

    if (cdr.size < kHeader ||
        cdr.size > type.SizeBounds().max_xcdr1_bytes ||
        native_capacity < type.SizeBounds().native_bytes) {
        return score::MakeUnexpected(
            ::dds::DdsGwError::BadParameter);
    }

    // Validate XCDR1 encapsulation.
    if (cdr.data[0] != 0U ||
        cdr.data[1] > 1U ||
        cdr.data[2] != 0U ||
        (cdr.data[3] & ~0x03U) != 0U) {
        return score::MakeUnexpected(
            ::dds::DdsGwError::BadParameter);
    }

    const bool wire_little =
        cdr.data[1] == 1U;

    auto* native =
        static_cast<std::uint8_t*>(native_destination);

    // Pass 1:
    // Validate complete CDR including trailing padding.
    // Native destination remains untouched.
    auto checked = DecodePass(
        cdr,
        *dynamic,
        native,
        native_capacity,
        wire_little,
        true);

    if (!checked.has_value()) {
        return score::Unexpected{checked.error()};
    }

    // Safe for the agreed trivial inline native ABI.
    // This clears unused native string storage too.
    std::memset(
        native,
        0,
        type.SizeBounds().native_bytes);

    // Pass 2:
    // Decode actual values into native layout.
    return DecodePass(
        cdr,
        *dynamic,
        native,
        native_capacity,
        wire_little,
        false);
}

} // namespace dds_gateway::dds
