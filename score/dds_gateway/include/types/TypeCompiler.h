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
#ifndef DDS_GATEWAY_TYPES_TYPE_COMPILER_H
#define DDS_GATEWAY_TYPES_TYPE_COMPILER_H

#include "score/dds_gateway/include/types/DynamicType.h"

#include "score/json/json_parser.h"
#include "score/result/result.h"

#include <memory>
#include <string_view>

namespace dds_gateway::dds {

class TypeRegistry;

/**
 * @brief Compile one datatype and calculate its layout.
 *
 * The compiler receives the representation selected
 * for this particular datatype.
 *
 * It calculates type-local bounds but never modifies
 * gateway-wide RuntimeCapacity.
 */
class TypeCompiler final {
public:
    /**
     * @brief Compile one configured datatype.
     *
     * @param definition
     *     Parsed JSON typeDefinition.
     *
     * @param id
     *     Configuration ID, e.g. DoorStatus.
     *
     * @param dds_type_name
     *     Fully qualified DDS type name.
     *
     * @param representation
     *     Per-datatype default_representation.
     *
     * @param registry
     *     Previously compiled dependency types.
     *
     * @return An owned, unregistered DynamicType.
     *
     * The returned type contains:
     * - Native alignment and layout metadata.
     * - Native maximum sample size.
     * - Supported XCDR representation bounds.
     * - The configured default representation.
     *
     * Reject a default representation that the
     * compiled datatype cannot support.
     */
    score::Result<std::unique_ptr<DynamicType>>
    Compile(
        const score::json::Object& definition,
        std::string_view id,
        std::string_view dds_type_name,
        DataRepresentation representation,
        const TypeRegistry& registry) const;
};

} // namespace dds_gateway::dds

#endif // DDS_GATEWAY_TYPES_TYPE_COMPILER_H
