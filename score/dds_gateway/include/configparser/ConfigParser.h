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
#ifndef DDS_GATEWAY_CONFIGPARSER_CONFIGPARSER_H
#define DDS_GATEWAY_CONFIGPARSER_CONFIGPARSER_H

#include "score/dds_gateway/include/configparser/Config.h"

#include "score/json/json_parser.h"
#include "score/result/result.h"

#include <map>

namespace dds_gateway::config {

/**
 * @brief Parse gateway configuration and calculate
 * configuration-derived capacity.
 *
 * Does not compile datatypes, calculate CDR bounds,
 * create middleware objects or start callbacks.
 */
class ConfigParser final {
public:
    /**
     * @brief Parse and validate the complete configuration.
     *
     * Required processing:
     *
     * 1. Parse TransportConfig.
     * 2. Parse all datatype definitions.
     * 3. Parse both directional route sets.
     * 4. Build local and remote service groups.
     * 5. Build deduplicated transport connector keys.
     * 6. Validate the final configuration structure.
     * 7. Fill configuration-derived RuntimeCapacity.
     *
     * On success, the datatype maximum-size fields
     * remain zero until BuildTypeRegistry executes.
     */
    score::Result<ParsedGatewayConfiguration>
    Parse(score::json::Any& root);

private:
    score::Result<void> ParseTransport(
        score::json::Any& root,
        ParsedConfig& config);

    /**
     * @brief Parse each dataTypes entry.
     *
     * Read:
     *   id
     *   dds_type_name
     *   default_representation
     *   typeDefinition
     *
     * Convert XCDR1/XCDR2 into DataRepresentation.
     *
     * Reject invalid representation strings,
     * missing required fields and duplicate IDs.
     */
    score::Result<void> ParseTypes(
        score::json::Any& root,
        ParsedConfig& config);

    score::Result<void> ParseRoutes(
        score::json::Any& root,
        ParsedConfig& config);

    /**
     * @brief Parse optional explicit service discovery section.
     */
    score::Result<void> ParseExplicitServiceDiscovery(
        score::json::Any& root,
        ParsedConfig& config);

    /**
     * @brief Build final service/event groupings
     * and event-to-route associations.
     */
    score::Result<void> BuildServiceGroups(
        ParsedConfig& config);

    /**
     * @brief Build deduplicated transport connector keys.
     */
    score::Result<void> BuildTransportKeys(
        ParsedConfig& config);

    /**
     * @brief Validate structural configuration.
     *
     * Check service and event identity uniqueness,
     * route direction, route indices, matching
     * event/route datatype IDs, queue depths,
     * domain IDs and connector configuration.
     *
     * Compiled datatype validity is checked later
     * by BuildTypeRegistry().
     */
    score::Result<void> Validate(
        const ParsedConfig& config) const;

    /**
     * @brief Fill only configuration-derived capacity.
     *
     * Updates:
     *   local_services
     *   remote_services
     *   local_events
     *   remote_events
     *   mwcom_to_dds_routes
     *   dds_to_mwcom_routes
     *   dds_domains
     *   route_references
     *   outgoing_sd_connectors
     *   incoming_sd_connectors
     *   admin_topics
     *
     * Must not update native/CDR maximum sizes.
     *
     * Use checked arithmetic and commit only
     * after all counts are valid.
     */
    score::Result<void> BuildCapacity(
        const ParsedConfig& config,
        runtime::RuntimeCapacity& capacity) const;
};

} // namespace dds_gateway::config

#endif  // DDS_GATEWAY_CONFIGPARSER_CONFIGPARSER_H
