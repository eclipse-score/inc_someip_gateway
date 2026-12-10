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
#ifndef DDS_GATEWAY_DDSD_ADMIN_ADMINTOPICSCHEMA_H
#define DDS_GATEWAY_DDSD_ADMIN_ADMINTOPICSCHEMA_H

#include <string_view>

namespace dds_gateway::ddsd::admin
{

/// @brief The Explicit Service Discovery Admin Topic schema, as JSON --
/// the exact same shape as one entry in gateway_config.json's "dataTypes"
/// array. This is the SINGLE SOURCE OF TRUTH for the Admin Topic's wire
/// layout: AdminTopicBuilder.cpp compiles it via dds::DynamicType::Create()
/// to build the DDS dynamic type, and AdminTopicCodec.cpp's field order and
/// types (Encode/DecodeAdminTopicSample) must match it exactly -- both
/// consume THIS constant rather than each hand-maintaining their own copy.
///
/// Field layout (order matters -- CycloneDDS's dynamic type autoid is
/// DDS_DYNAMIC_TYPE_AUTOID_SEQUENTIAL, so member order determines wire
/// member IDs; AdminTopicCodec.cpp's manual CDR read/write order mirrors
/// this exactly):
///   1. provider_id   (uint16, KEY)
///   2. service_id    (uint16, KEY)
///   3. instance_id   (uint16, KEY)
///   4. guid          (string, bounded 64, payload only)
///   5. state         (uint8,  payload only -- AvailabilityState, AdminTopicTypes.h)
///   6. epoch         (uint32, payload only -- AdminTopicTypes.h)
constexpr std::string_view kAdminTopicSchemaJson = R"json(
{
  "id": "dds_gateway.admin.ServiceAvailability",
  "dds_type_name": "dds_gateway::admin::ServiceAvailability",
  "default_representation": "XCDR1",
  "typeDefinition": [
    { "name": "provider_id", "kind": "uint16", "key": true },
    { "name": "service_id",  "kind": "uint16", "key": true },
    { "name": "instance_id", "kind": "uint16", "key": true },
    { "name": "guid",        "kind": "string", "maxLength": 64 },
    { "name": "state",       "kind": "uint8" },
    { "name": "epoch",       "kind": "uint32" }
  ]
}
)json";

} // namespace dds_gateway::ddsd::admin

#endif  // DDS_GATEWAY_DDSD_ADMIN_ADMINTOPICSCHEMA_H
