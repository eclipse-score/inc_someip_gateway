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
#ifndef DDSGATEWAY_TYPES_IDATATYPE_H
#define DDSGATEWAY_TYPES_IDATATYPE_H

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace dds_gateway::dds {

/**
 * @brief Runtime datatype kind used by the compiled
 * dynamic type model.
 *
 * TypeCompiler converts the textual JSON "kind"
 * into this enum during initialization.
 *
 * Runtime serialization/deserialization must use
 * this enum rather than repeatedly comparing strings.
 */
enum class DataTypeKind : std::uint8_t
{
    kBool,

    kInt8,
    kUint8,

    kInt16,
    kUint16,

    kInt32,
    kUint32,

    kInt64,
    kUint64,

    kFloat32,
    kFloat64,

    kString,

    kStruct,
    kArray,
    kSequence
};

/**
 * @brief CDR representation configured independently
 * for each datatype.
 */
enum class DataRepresentation {
    kXcdr1,
    kXcdr2
};

/**
 * @brief Maximum storage requirements of a compiled type.
 *
 * native_bytes includes native layout padding.
 *
 * CDR bounds include the 4-byte encapsulation header
 * but exclude SOCom and RTPS framing.
 *
 * A representation's bound is valid only when its
 * corresponding supports_* flag is true.
 */
struct TypeSizeBounds final {
    std::size_t native_bytes{0};

    std::size_t max_xcdr1_bytes{0};
    std::size_t max_xcdr2_bytes{0};

    bool supports_xcdr1{false};
    bool supports_xcdr2{false};
};

/**
 * @brief Immutable compiled datatype interface.
 *
 * TypeRegistry owns the compiled object.
 *
 * LocalServiceInstance and RemoteServiceInstance
 * borrow const IDataType* pointers from it.
 *
 * The pointer must remain valid for the entire
 * lifetime of the associated event context.
 */
class IDataType {
public:
    virtual ~IDataType() = default;

    virtual std::string_view Id()
        const noexcept = 0;

    virtual std::string_view Name()
        const noexcept = 0;

    virtual std::string_view DdsTypeName()
        const noexcept = 0;

    virtual DataRepresentation DefaultRepresentation()
        const noexcept = 0;

    virtual std::size_t Alignment()
        const noexcept = 0;

    virtual const TypeSizeBounds& SizeBounds()
        const noexcept = 0;

    /**
     * @brief Return the bound for this datatype's
     * configured default representation.
     *
     * Precondition:
     * TypeCompiler has verified that the selected
     * representation is supported.
     */
    std::size_t DefaultSerializedSize()
        const noexcept
    {
        const auto& bounds = SizeBounds();

        return DefaultRepresentation()
                   == DataRepresentation::kXcdr1
            ? bounds.max_xcdr1_bytes
            : bounds.max_xcdr2_bytes;
    }
};

} // namespace dds_gateway::dds

#endif // DDSGATEWAY_TYPES_IDATATYPE_H
