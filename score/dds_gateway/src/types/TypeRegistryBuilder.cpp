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
#include "score/dds_gateway/include/types/TypeRegistryBuilder.h"
#include "score/dds_gateway/include/types/TypeCompiler.h"
#include "score/dds_gateway/include/error/DdsGwError.h"
#include "score/json/json_parser.h"

#include <algorithm>

namespace dds_gateway::dds {

score::Result<TypeRegistry> BuildTypeRegistry(
    const config::ParsedConfig& config,
    runtime::RuntimeCapacity& capacity) {

    TypeRegistry registry;
    TypeCompiler compiler;
    score::json::JsonParser json_parser;

    // 1-5: Compile and register each configured TypeDefinition
    for (const auto& type_def : config.data_types) {
        auto parse_res = json_parser.FromBuffer(type_def.definition);
        if (!parse_res.has_value()) {
            return score::MakeUnexpected(::dds::DdsGwError::InvalidConfigurationFormat,
                                         "Failed to parse typeDefinition JSON for type: " + type_def.id);
        }

        auto& json_any = parse_res.value();
        score::Result<std::unique_ptr<DynamicType>> compile_res =
            score::MakeUnexpected(::dds::DdsGwError::InvalidConfigurationFormat);

        if (auto obj_res = json_any.As<score::json::Object>(); obj_res.has_value()) {
            const auto& def_obj = obj_res.value().get();
            compile_res = compiler.Compile(def_obj, type_def.id,
                                           type_def.dds_type_name,
                                           type_def.default_representation, registry);
        } else if (json_any.As<score::json::List>().has_value()) {
            score::json::Object def_obj;
            def_obj.emplace("typeDefinition", std::move(json_any));
            compile_res = compiler.Compile(def_obj, type_def.id,
                                           type_def.dds_type_name,
                                           type_def.default_representation, registry);
        } else {
            return score::MakeUnexpected(::dds::DdsGwError::InvalidConfigurationFormat,
                                         "typeDefinition must be a JSON list or object for type: " + type_def.id);
        }

        if (!compile_res.has_value()) {
            return score::Unexpected{compile_res.error()};
        }

        auto add_res = registry.Add(std::move(compile_res).value());
        if (!add_res.has_value()) {
            return score::Unexpected{add_res.error()};
        }
    }

    // 6-9: Calculate max native and max serialized CDR sizes across referenced events
    std::size_t max_local_native = 0U;
    std::size_t max_local_cdr = 0U;
    std::size_t max_remote_native = 0U;
    std::size_t max_remote_cdr = 0U;

    // Check local services
    for (const auto& svc : config.local_services) {
        for (const auto& ev : svc.events) {
            const auto* dt = registry.Find(ev.data_type_id);
            if (dt == nullptr) {
                return score::MakeUnexpected(::dds::DdsGwError::BadParameter,
                                             "Local event references unknown data_type_id: " + ev.data_type_id);
            }
            const auto& bounds = dt->SizeBounds();
            max_local_native = std::max(max_local_native, bounds.native_bytes);
            max_local_cdr = std::max(max_local_cdr, bounds.max_xcdr1_bytes);
        }
    }

    // Check remote services
    for (const auto& svc : config.remote_services) {
        for (const auto& ev : svc.events) {
            const auto* dt = registry.Find(ev.data_type_id);
            if (dt == nullptr) {
                return score::MakeUnexpected(::dds::DdsGwError::BadParameter,
                                             "Remote event references unknown data_type_id: " + ev.data_type_id);
            }
            const auto& bounds = dt->SizeBounds();
            max_remote_native = std::max(max_remote_native, bounds.native_bytes);
            max_remote_cdr = std::max(max_remote_cdr, bounds.max_xcdr1_bytes);
        }
    }

    // Validate and scan route lists
    for (const auto& r : config.mwcom_to_dds_routes) {
        const auto* dt = registry.Find(r.data_type_id);
        if (dt == nullptr) {
            return score::MakeUnexpected(::dds::DdsGwError::DynamicTypeNotFound);
        }
        max_local_native = std::max(max_local_native, dt->SizeBounds().native_bytes);
        max_local_cdr = std::max(max_local_cdr, dt->SizeBounds().max_xcdr1_bytes);
    }
    for (const auto& r : config.dds_to_mwcom_routes) {
        const auto* dt = registry.Find(r.data_type_id);
        if (dt == nullptr) {
            return score::MakeUnexpected(::dds::DdsGwError::DynamicTypeNotFound);
        }
        max_remote_native = std::max(max_remote_native, dt->SizeBounds().native_bytes);
        max_remote_cdr = std::max(max_remote_cdr, dt->SizeBounds().max_xcdr1_bytes);
    }

    // Combined maximum across local and remote
    std::size_t max_native = std::max(max_local_native, max_remote_native);
    std::size_t max_cdr = std::max(max_local_cdr, max_remote_cdr);

    // If no events were defined but types exist, evaluate max across all registered types
    if (max_cdr == 0U && registry.Size() > 0U) {
        for (const auto& type_def : config.data_types) {
            if (const auto* dt = registry.Find(type_def.id); dt != nullptr) {
                max_native = std::max(max_native, dt->SizeBounds().native_bytes);
                max_cdr = std::max(max_cdr, dt->SizeBounds().max_xcdr1_bytes);
            }
        }
    }

    // 10: Validate usable SOCom payload capacity against transport limits
    if (config.transport.max_ipc_message_bytes > 0U &&
        max_cdr > config.transport.max_ipc_message_bytes) {
        return score::MakeUnexpected(::dds::DdsGwError::InvalidConfigurationValue,
                                     "Calculated max_CDR exceeds transport.max_ipc_message_bytes");
    }

    // Commit capacity updates
    capacity.max_native_sample_bytes = max_native;
    capacity.max_cdr_sample_bytes = max_cdr;

    // Set max_CDR in TypeRegistry (for slot_size initialization)
    registry.SetMaxCdrSize(max_cdr);

    return registry;
}

} // namespace dds_gateway::dds

namespace dds_gateway::service {

score::Result<TypeRegistry> BuildTypeRegistry(const config::ParsedConfig& config) {
    runtime::RuntimeCapacity dummy_capacity{};
    return ::dds_gateway::dds::BuildTypeRegistry(config, dummy_capacity);
}

} // namespace dds_gateway::service
