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
#ifndef DDSGATEWAY_TYPES_DYNAMICTYPE_H
#define DDSGATEWAY_TYPES_DYNAMICTYPE_H

#include "score/dds_gateway/include/types/IDataType.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace dds_gateway::dds {

struct CdrMemberLayout final {
    std::size_t alignment{1U};
    std::size_t max_encoded_size{0U};
};

struct DynamicMember final {
    std::string name;
    std::uint32_t member_id{0U};

    /**
     * @brief Exact compiled datatype of this member.
     *
     * Examples:
     * kUint32, kFloat32, kBool, kString.
     *
     * Converted once from JSON "kind" by TypeCompiler.
     */
    DataTypeKind kind{DataTypeKind::kBool};

    /**
     * @brief Referenced datatype ID for composite types.
     *
     * Empty for primitive types.
     */
    std::string type_id;

    /**
     * @brief Configured collection/string bound.
     *
     * For strings and bounded sequences, this is the maximum
     * number of elements.
     *
     * For fixed arrays, this is the fixed element count.
     *
     * Zero when not applicable.
     */
    std::size_t max_length{0U};

    std::size_t native_offset{0U};
    std::size_t native_size{0U};
    CdrMemberLayout xcdr1{};
    CdrMemberLayout xcdr2{}; // reserved: supports_xcdr2 remains false
};

/**
 * @brief Concrete compiled datatype.
 *
 * Constructed by TypeCompiler.
 * Owned by the sole TypeRegistry.
 *
 * Stores the representation from the datatype's
 * default_representation configuration field.
 */
class DynamicType final : public IDataType {
public:
    DynamicType(
        std::string id,
        std::string name,
        std::string dds_type_name,
        DataRepresentation representation,
        std::size_t alignment,
        std::vector<DynamicMember> members,
        TypeSizeBounds bounds);

    ~DynamicType() override = default;

    DynamicType(const DynamicType&) = delete;
    DynamicType& operator=(const DynamicType&) = delete;

    DynamicType(DynamicType&&) = default;
    DynamicType& operator=(DynamicType&&) = default;

    std::string_view Id()
        const noexcept override;

    std::string_view Name()
        const noexcept override;

    std::string_view DdsTypeName()
        const noexcept override;

    DataRepresentation DefaultRepresentation()
        const noexcept override;

    std::size_t Alignment()
        const noexcept override;

    const TypeSizeBounds& SizeBounds()
        const noexcept override;

    const std::vector<DynamicMember>& Members()
        const noexcept;

private:
    std::string id_;
    std::string name_;
    std::string dds_type_name_;

    DataRepresentation representation_{
        DataRepresentation::kXcdr1};

    std::size_t alignment_{1};

    std::vector<DynamicMember> members_;
    TypeSizeBounds bounds_{};
};

} // namespace dds_gateway::dds

#endif // DDSGATEWAY_TYPES_DYNAMICTYPE_H
