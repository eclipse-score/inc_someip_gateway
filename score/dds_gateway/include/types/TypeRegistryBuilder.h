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
#ifndef DDS_GATEWAY_TYPES_TYPE_REGISTRY_BUILDER_H
#define DDS_GATEWAY_TYPES_TYPE_REGISTRY_BUILDER_H

#include "score/dds_gateway/include/configparser/Config.h"
#include "score/dds_gateway/include/runtime/RuntimeCapacity.h"
#include "score/dds_gateway/include/types/TypeRegistry.h"
#include "score/result/result.h"

namespace dds_gateway::dds {

/**
 * @brief Compile all datatypes and finalize sample capacity.
 *
 * The configuration parser has already calculated
 * service, event, route, domain and connector counts.
 *
 * For each configured TypeDefinition:
 *
 * 1. Parse its typeDefinition JSON.
 * 2. Resolve its datatype dependencies.
 * 3. Compile it using its own default_representation.
 * 4. Validate native and CDR bounds.
 * 5. Register it in the sole TypeRegistry.
 *
 * After compiling all datatypes:
 *
 * 6. Resolve every configured local and remote
 *    EventGroup::data_type_id.
 *
 * 7. Validate every route's datatype association.
 *
 * 8. Validate compiled native metadata against the
 *    configured mw::com DataTypeMetaInfo.
 *
 * 9. Calculate maximum native and serialized sizes
 *    across referenced event datatypes.
 *
 * 10. Validate usable SOCom payload capacity.
 *
 * Updates ONLY:
 *
 *   capacity.max_native_sample_bytes
 *   capacity.max_cdr_sample_bytes
 *
 * The CDR maximum uses each datatype's own
 * DefaultRepresentation().
 *
 * Calculate both maxima locally and commit them
 * only after all compilation and validation succeeds.
 *
 * Does not create middleware objects.
 */
score::Result<TypeRegistry> BuildTypeRegistry(
    const config::ParsedConfig& config,
    runtime::RuntimeCapacity& capacity);

} // namespace dds_gateway::dds

#endif // DDS_GATEWAY_TYPES_TYPE_REGISTRY_BUILDER_H
