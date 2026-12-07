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
#include "score/dds_gateway/include/types/TypeCompiler.h"
#include "score/dds_gateway/include/types/TypeRegistry.h"
#include "score/dds_gateway/include/types/TypeHelpers.h"
#include "score/dds_gateway/include/error/DdsGwError.h"

#include "score/json/json_parser.h"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace dds_gateway::dds {

namespace {

struct ScalarLayout final {
    std::size_t native_size;
    std::size_t native_align;
    std::size_t cdr_size;
    std::size_t cdr_align;
};

ScalarLayout Layout(DataTypeKind k) noexcept
{
    switch (k) {
    case DataTypeKind::kBool:
        return {sizeof(bool), alignof(bool), 1U, 1U};

    case DataTypeKind::kInt8:
        return {sizeof(std::int8_t), alignof(std::int8_t), 1U, 1U};

    case DataTypeKind::kUint8:
        return {sizeof(std::uint8_t), alignof(std::uint8_t), 1U, 1U};

    case DataTypeKind::kInt16:
        return {sizeof(std::int16_t), alignof(std::int16_t), 2U, 2U};

    case DataTypeKind::kUint16:
        return {sizeof(std::uint16_t), alignof(std::uint16_t), 2U, 2U};

    case DataTypeKind::kInt32:
        return {sizeof(std::int32_t), alignof(std::int32_t), 4U, 4U};

    case DataTypeKind::kUint32:
        return {sizeof(std::uint32_t), alignof(std::uint32_t), 4U, 4U};

    case DataTypeKind::kInt64:
        return {sizeof(std::int64_t), alignof(std::int64_t), 8U, 8U};

    case DataTypeKind::kUint64:
        return {sizeof(std::uint64_t), alignof(std::uint64_t), 8U, 8U};

    case DataTypeKind::kFloat32:
        return {sizeof(float), alignof(float), 4U, 4U};

    case DataTypeKind::kFloat64:
        return {sizeof(double), alignof(double), 8U, 8U};

    default:
        return {0U, 0U, 0U, 0U};
    }
}

score::Result<DataTypeKind> ParseKind(std::string_view s)
{
    if (s == "bool" || s == "boolean")
        return DataTypeKind::kBool;

    if (s == "int8" || s == "int8_t")
        return DataTypeKind::kInt8;

    if (s == "uint8" || s == "uint8_t")
        return DataTypeKind::kUint8;

    if (s == "int16" || s == "int16_t")
        return DataTypeKind::kInt16;

    if (s == "uint16" || s == "uint16_t")
        return DataTypeKind::kUint16;

    if (s == "int32" || s == "int32_t")
        return DataTypeKind::kInt32;

    if (s == "uint32" || s == "uint32_t")
        return DataTypeKind::kUint32;

    if (s == "int64" || s == "int64_t")
        return DataTypeKind::kInt64;

    if (s == "uint64" || s == "uint64_t")
        return DataTypeKind::kUint64;

    if (s == "float" || s == "float32")
        return DataTypeKind::kFloat32;

    if (s == "double" || s == "float64")
        return DataTypeKind::kFloat64;

    if (s == "string")
        return DataTypeKind::kString;

    return score::MakeUnexpected(
        ::dds::DdsGwError::Unsupported);
}

// CHANGED:
// Calculate a safe worst-case CDR buffer bound.
//
// For every field, reserve:
//   maximum possible preceding alignment padding
//   + maximum encoded field size.
//
// This does not assume that all strings reach their
// maximum length simultaneously.
//
// Final padding is added to match the verified
// Cyclone DDS serialized-data buffer contract.
//
// The result is a conservative allocation bound,
// not necessarily the exact maximum wire size.
score::Result<std::size_t> CalculateMaxXcdr1Bytes(
    const std::vector<DynamicMember>& members)
{
    std::size_t body_bound = 0U;

    for (std::size_t i = 0U; i < members.size(); ++i)
    {
        const auto& member = members[i];

        const std::size_t alignment =
            member.xcdr1.alignment;

        // Validate power-of-two alignment.
        if (alignment == 0U ||
            (alignment & (alignment - 1U)) != 0U)
        {
            return score::MakeUnexpected(
                ::dds::DdsGwError::InvalidConfigurationValue);
        }

        // First member starts at body offset zero.
        // Subsequent members may require alignment.
        const std::size_t max_padding =
            (i == 0U) ? 0U : (alignment - 1U);

        std::size_t next = 0U;

        if (!CheckedAdd(
                body_bound,
                max_padding,
                next) ||
            !CheckedAdd(
                next,
                member.xcdr1.max_encoded_size,
                body_bound))
        {
            return score::MakeUnexpected(
                ::dds::DdsGwError::InvalidConfigurationValue);
        }
    }

    // CHANGED:
    // Align the worst-case body capacity to 4 bytes.
    std::size_t padded_body_bound = 0U;

    if (!CheckedAlign4(
            body_bound,
            padded_body_bound))
    {
        return score::MakeUnexpected(
            ::dds::DdsGwError::InvalidConfigurationValue);
    }

    // Include the 4-byte CDR encapsulation header.
    std::size_t total = 0U;

    if (!CheckedAdd(
            4U,
            padded_body_bound,
            total))
    {
        return score::MakeUnexpected(
            ::dds::DdsGwError::InvalidConfigurationValue);
    }

    return total;
}

score::Result<std::unique_ptr<DynamicType>>
CompileMemberObjects(
    const std::vector<const score::json::Object*>& ptrs,
    std::string_view id,
    std::string_view dds_name,
    DataRepresentation representation)
{
    if (id.empty() || dds_name.empty()) {
        return score::MakeUnexpected(
            ::dds::DdsGwError::BadParameter);
    }

    if (representation != DataRepresentation::kXcdr1 &&
        representation != DataRepresentation::kXcdr2) 
    {
        return score::MakeUnexpected(
            ::dds::DdsGwError::Unsupported);
    }

    if (ptrs.empty()) {
        return score::MakeUnexpected(
            ::dds::DdsGwError::InvalidConfigurationValue);
    }

    if (ptrs.size() - 1U >
        std::numeric_limits<std::uint32_t>::max()) {
        return score::MakeUnexpected(
            ::dds::DdsGwError::InvalidConfigurationValue);
    }

    std::vector<DynamicMember> members;
    members.reserve(ptrs.size());

    std::set<std::string> names;
    std::set<std::uint32_t> ids;

    std::size_t native_cursor = 0U;
    std::size_t max_native_align = 1U;

    for (const auto* p : ptrs) {
        if (p == nullptr) {
            return score::MakeUnexpected(
                ::dds::DdsGwError::InvalidConfigurationFormat);
        }

        const auto& obj = *p;

        const auto name_it = obj.find("name");
        const auto kind_it = obj.find("kind");

        if (name_it == obj.end() ||
            kind_it == obj.end()) {
            return score::MakeUnexpected(
                ::dds::DdsGwError::MissingRequiredField);
        }

        const auto name_res =
            name_it->second.As<std::string>();

        const auto kind_res =
            kind_it->second.As<std::string>();

        if (!name_res.has_value() ||
            !kind_res.has_value() ||
            name_res.value().get().empty()) {
            return score::MakeUnexpected(
                ::dds::DdsGwError::InvalidConfigurationValue);
        }

        std::string name = name_res.value().get();

        if (!names.insert(name).second) {
            return score::MakeUnexpected(
                ::dds::DdsGwError::DuplicateConfigurationEntry);
        }

        auto parsed = ParseKind(kind_res.value().get());

        if (!parsed.has_value()) {
            return score::Unexpected{parsed.error()};
        }

        const auto kind = parsed.value();

        if (obj.find("id") != obj.end() ||
            obj.find("type_id") != obj.end() ||
            obj.find("type") != obj.end()) {
            return score::MakeUnexpected(
                ::dds::DdsGwError::InvalidConfigurationValue);
        }

        std::uint32_t member_id =
            static_cast<std::uint32_t>(members.size());

        const auto mid = obj.find("member_id");

        if (mid != obj.end()) {
            const auto val =
                mid->second.As<std::uint32_t>();

            if (!val.has_value()) {
                return score::MakeUnexpected(
                    ::dds::DdsGwError::InvalidConfigurationValue);
            }

            member_id = val.value();
        }

        if (!ids.insert(member_id).second) {
            return score::MakeUnexpected(
                ::dds::DdsGwError::DuplicateConfigurationEntry);
        }

        std::size_t max_length = 0U;
        const auto ml = obj.find("max_length");

        if (kind == DataTypeKind::kString) {
            if (ml == obj.end()) {
                return score::MakeUnexpected(
                    ::dds::DdsGwError::MissingRequiredField);
            }

            const auto v = ml->second.As<std::size_t>();

            if (!v.has_value() ||
                v.value() == 0U ||
                v.value() >=
                    std::numeric_limits<std::uint32_t>::max()) {
                return score::MakeUnexpected(
                    ::dds::DdsGwError::InvalidConfigurationValue);
            }

            max_length = v.value();

        } else if (ml != obj.end()) {
            return score::MakeUnexpected(
                ::dds::DdsGwError::InvalidConfigurationValue);
        }

        ScalarLayout layout{};

        if (kind == DataTypeKind::kString) {
            // UNCHANGED CONTRACT:
            // Native mw::com string is inline:
            // char[max_length + 1]
            //
            // The last byte is reserved for '\0'.
            layout.native_align = 1U;
            layout.cdr_align = 4U;

            if (!CheckedAdd(
                    max_length,
                    1U,
                    layout.native_size) ||
                !CheckedAdd(
                    4U,
                    layout.native_size,
                    layout.cdr_size)) {
                return score::MakeUnexpected(
                    ::dds::DdsGwError::InvalidConfigurationValue);
            }

        } else {
            layout = Layout(kind);

            if (layout.native_size == 0U ||
                layout.cdr_size == 0U ||
                layout.native_size != layout.cdr_size) {
                return score::MakeUnexpected(
                    ::dds::DdsGwError::Unsupported);
            }
        }

        std::size_t native_start = 0U;

        if (!CheckedPlaceField(
                native_cursor,
                layout.native_align,
                layout.native_size,
                native_start)) {
            return score::MakeUnexpected(
                ::dds::DdsGwError::InvalidConfigurationValue);
        }

        max_native_align = std::max(
            max_native_align,
            layout.native_align);

        DynamicMember member{};

        member.name = std::move(name);
        member.member_id = member_id;
        member.kind = kind;
        member.max_length = max_length;

        member.native_offset = native_start;
        member.native_size = layout.native_size;

        member.xcdr1.alignment = layout.cdr_align;
        member.xcdr1.max_encoded_size = layout.cdr_size;

        members.push_back(std::move(member));
    }

    TypeSizeBounds bounds{};

    if (!CheckedAlign(
            native_cursor,
            max_native_align,
            bounds.native_bytes)) {
        return score::MakeUnexpected(
            ::dds::DdsGwError::InvalidConfigurationValue);
    }

    // CHANGED: safe worst-case CDR bound.
    auto cdr_bound = CalculateMaxXcdr1Bytes(members);

    if (!cdr_bound.has_value()) {
        return score::Unexpected{cdr_bound.error()};
    }

    bounds.max_xcdr1_bytes = cdr_bound.value();
    bounds.max_xcdr2_bytes = 0U;

    bounds.supports_xcdr1 = true;
    bounds.supports_xcdr2 = false;

    return std::make_unique<DynamicType>(
        std::string{id},
        std::string{id},
        std::string{dds_name},
        representation,
        max_native_align,
        std::move(members),
        bounds);
}

} // namespace

score::Result<std::unique_ptr<DynamicType>>
TypeCompiler::Compile(
    const score::json::Object& definition,
    std::string_view id,
    std::string_view dds_type_name,
    DataRepresentation representation,
    const TypeRegistry& registry) const
{
    (void)registry;

    const auto it = definition.find("typeDefinition");

    if (it == definition.end()) {
        return score::MakeUnexpected(
            ::dds::DdsGwError::MissingRequiredField);
    }

    const auto list = it->second.As<score::json::List>();

    if (!list.has_value()) {
        return score::MakeUnexpected(
            ::dds::DdsGwError::InvalidConfigurationFormat);
    }

    std::vector<const score::json::Object*> ptrs;
    ptrs.reserve(list.value().get().size());

    for (const auto& item : list.value().get()) {
        const auto obj = item.As<score::json::Object>();

        if (!obj.has_value()) {
            return score::MakeUnexpected(
                ::dds::DdsGwError::InvalidConfigurationFormat);
        }

        ptrs.push_back(&obj.value().get());
    }

    return CompileMemberObjects(
        ptrs,
        id,
        dds_type_name,
        representation);
}

} // namespace dds_gateway::dds
