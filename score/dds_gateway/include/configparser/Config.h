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
#ifndef DDS_GATEWAY_CONFIGPARSER_CONFIG_H
#define DDS_GATEWAY_CONFIGPARSER_CONFIG_H

#include "score/dds_gateway/include/types/GatewayTypes.h"
#include "score/dds_gateway/include/runtime/RuntimeCapacity.h"
#include "score/dds_gateway/include/network/TransportConfig.h"
#include "score/dds_gateway/include/types/IDataType.h"

#include "score/mw/com/impl/data_type_meta_info.h"

#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace dds_gateway::config {

struct DdsEndpoint final {
    std::vector<std::uint32_t> domain_ids;
    std::string topic_name;
};

struct MwcomEndpoint final {
    std::string instance_specifier;
    std::string event_name;
};

/**
 * @brief Mapping of one DDS domain to an explicit service discovery admin topic.
 */
struct AdminTopicInfo final {
    std::uint32_t domain_id{0};
    std::string admin_topic;
};

/**
 * @brief Optional explicit service discovery configuration.
 */
struct ExplicitServiceDiscoveryConfig final {
    bool enabled{false};
    std::vector<AdminTopicInfo> admin_topics;
};

/**
 * @brief One directional configured route.
 *
 * A valid route has exactly one of these pairs:
 *
 *   mwcom_source + dds_dest
 *
 * or:
 *
 *   dds_source + mwcom_dest
 *
 * data_type_id identifies the compiled datatype
 * shared with the associated EventGroup.
 */
struct RouteInfo final {
    std::string data_type_id;

    service::ServiceKey service{};
    service::EventId event_id{};

    std::uint32_t queue_depth{1};

    std::optional<MwcomEndpoint> mwcom_source;
    std::optional<DdsEndpoint> dds_dest;

    std::optional<DdsEndpoint> dds_source;
    std::optional<MwcomEndpoint> mwcom_dest;
};

/**
 * @brief One event within a configured service.
 *
 * The datatype is referenced by ID during parsing.
 * The corresponding service instance resolves it
 * into a borrowed IDataType* during construction.
 */
struct EventGroup final {
    service::EventId event_id{};

    std::string event_name;
    std::string data_type_id;

    std::uint32_t queue_depth{1};

    std::vector<service::RouteIndex> route_indices;
};

struct ServiceGroup final {
    service::ServiceKey key{};

    std::string instance_specifier;

    std::optional<service::ProviderId>
        expected_provider_id;

    std::vector<EventGroup> events;
};

/**
 * @brief Source configuration of one DDS datatype.
 *
 * Example:
 *
 * {
 *   "id": "DoorStatus",
 *   "dds_type_name": "com::example::DoorStatus",
 *   "default_representation": "XCDR1",
 *   "typeDefinition": [...]
 * }
 *
 * definition retains the typeDefinition JSON content.
 */
struct TypeDefinition final {
    std::string id;
    std::string dds_type_name;

    dds::DataRepresentation default_representation{
        dds::DataRepresentation::kXcdr1};

    std::string definition;
};

/**
 * @brief Native metadata required by generic mw::com.
 *
 * BuildTypeRegistry validates this metadata against
 * the corresponding compiled native datatype layout.
 */
struct TypeSizing final {
    std::string data_type_id;

    score::mw::com::impl::DataTypeMetaInfo
        native_meta{};
};

/**
 * @brief Parsed and structurally validated configuration.
 *
 * Contains no compiled datatype objects.
 *
 * The complete TypeRegistry is built separately.
 */
struct ParsedConfig final {
    service::ProviderId local_provider_id{};

    dds_gateway::network::TransportConfig transport;

    std::vector<TypeDefinition> data_types;
    std::vector<TypeSizing> type_sizing;

    std::vector<RouteInfo> mwcom_to_dds_routes;
    std::vector<RouteInfo> dds_to_mwcom_routes;

    std::vector<ServiceGroup> local_services;
    std::vector<ServiceGroup> remote_services;

    std::set<std::uint32_t> unique_domain_ids;

    std::optional<ExplicitServiceDiscoveryConfig>
        explicit_service_discovery;
};

/**
 * @brief Output of ConfigParser.
 *
 * ConfigParser fills configuration-derived capacity.
 *
 * BuildTypeRegistry subsequently fills datatype-derived
 * maxima in the same capacity structure.
 */
struct ParsedGatewayConfiguration final {
    ParsedConfig config;
    runtime::RuntimeCapacity capacity;
};

} // namespace dds_gateway::config

#endif  // DDS_GATEWAY_CONFIGPARSER_CONFIG_H
