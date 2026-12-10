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
#include "score/dds_gateway/include/configparser/ConfigParser.h"
#include "score/dds_gateway/include/error/DdsGwError.h"

#include "score/json/json_writer.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <iterator>
#include <limits>
#include <set>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace dds_gateway::config {

namespace {

// Named constants instead of literal magic numbers
constexpr service::ProviderId kDefaultGatewaydProviderId{20001U};
constexpr service::ProviderId kDefaultDdsdProviderId{20002U};
constexpr std::uint32_t kDefaultQueueDepth{1U}; 


/**
 * @brief Safely perform unsigned addition on std::size_t values with overflow checking.
 *
 * @param a First operand.
 * @param b Second operand to add to the first.
 * @param[out] out Variable to store the resulting sum if no overflow occurs.
 * @return true If addition succeeded without overflowing std::size_t limits.
 * @return false If an arithmetic overflow was detected.
 */
bool CheckedAdd(std::size_t a, std::size_t b, std::size_t& out) noexcept {
    if (a > std::numeric_limits<std::size_t>::max() - b) {
        return false;
    }
    out = a + b;
    return true;
}

/**
 * @brief Check whether a string contains any whitespace characters.
 *
 * @param s String to inspect.
 * @return true If at least one whitespace character is present.
 * @return false If the string contains no whitespace.
 */
bool HasWhitespace(const std::string& s) noexcept {
    return std::any_of(s.begin(), s.end(),
                       [](unsigned char c) { return std::isspace(c) != 0; });
}

/**
 * @brief Read and validate an optional string field from a JSON object.
 *
 * If the key is present, validates that its value is a non-empty string.
 *
 * @param obj Parent JSON object to inspect.
 * @param key Attribute key name to look up.
 * @param[out] out Destination string updated with the parsed value if present.
 * @param type_msg Error message to emit if the value is not a string.
 * @param empty_msg Error message to emit if the string value is empty.
 * @return score::Result<bool> True if key was found and read, false if key was absent,
 *         or DdsGwError::InvalidConfigurationValue on format/value error.
 */
score::Result<bool> ReadOptionalString(const score::json::Object& obj, const char* key,
                                       std::string& out, const char* type_msg,
                                       const char* empty_msg) {
    auto it = obj.find(key);
    if (it == obj.end()) {
        return false;
    }
    auto s = it->second.As<std::string>();
    if (!s.has_value()) {
        return score::MakeUnexpected(::dds::DdsGwError::InvalidConfigurationValue, type_msg);
    }
    if (s.value().get().empty()) {
        return score::MakeUnexpected(::dds::DdsGwError::InvalidConfigurationValue, empty_msg);
    }
    out = s.value().get();
    return true;
}

/**
 * @brief Read and validate an optional strictly-positive size field from a JSON object.
 *
 * If the key is present, validates that its value is an unsigned integer greater than zero.
 *
 * @param obj Parent JSON object to inspect.
 * @param key Attribute key name to look up.
 * @param[out] out Destination size variable updated with the parsed value if present.
 * @param type_msg Error message to emit if the value is not an unsigned integer.
 * @param zero_msg Error message to emit if the value is zero.
 * @return score::Result<bool> True if key was found and read, false if key was absent,
 *         or DdsGwError::InvalidConfigurationValue on format/value error.
 */
score::Result<bool> ReadOptionalPositiveSize(const score::json::Object& obj, const char* key,
                                             std::size_t& out, const char* type_msg,
                                             const char* zero_msg) {
    auto it = obj.find(key);
    if (it == obj.end()) {
        return false;
    }
    auto v = it->second.As<std::size_t>();
    if (!v.has_value()) {
        return score::MakeUnexpected(::dds::DdsGwError::InvalidConfigurationValue, type_msg);
    }
    if (v.value() == 0U) {
        return score::MakeUnexpected(::dds::DdsGwError::InvalidConfigurationValue, zero_msg);
    }
    out = v.value();
    return true;
}

score::Result<bool> ReadOptionalSize(const score::json::Object& obj, const char* key,
                                     std::size_t& out, const char* type_msg) {
    auto it = obj.find(key);
    if (it == obj.end()) {
        return false;
    }
    auto v = it->second.As<std::size_t>();
    if (!v.has_value()) {
        return score::MakeUnexpected(::dds::DdsGwError::InvalidConfigurationValue, type_msg);
    }
    out = v.value();
    return true;
}

/**
 * @brief Read and validate the mandatory top-level provider identifier.
 *
 * Requires "provider_id" to be present in the root JSON object, formatted as
 * an unsigned 16-bit integer, and strictly greater than zero.
 *
 * @param root_obj Root configuration JSON object.
 * @return score::Result<std::uint16_t> Validated provider ID, or DdsGwError.
 */
score::Result<std::uint16_t> ReadRequiredProviderId(const score::json::Object& root_obj) {
    auto it = root_obj.find("provider_id");
    if (it == root_obj.end()) {
        return score::MakeUnexpected(::dds::DdsGwError::MissingRequiredField,
                                     "Missing required top-level 'provider_id'");
    }
    auto pid = it->second.As<std::uint16_t>();
    if (!pid.has_value()) {
        return score::MakeUnexpected(::dds::DdsGwError::InvalidConfigurationValue,
                                     "'provider_id' must be a valid uint16 integer");
    }
    if (pid.value() == 0U) {
        return score::MakeUnexpected(::dds::DdsGwError::InvalidConfigurationValue,
                                     "'provider_id' must be greater than zero");
    }
    return pid.value();
}

/**
 * @brief Extract pointer to the active DDS endpoint from a route based on direction.
 *
 * @param r Route information structure.
 * @param mwcom_to_dds True for mwcom-to-DDS routes (returns dds_dest),
 *                     false for DDS-to-mwcom routes (returns dds_source).
 * @return const DdsEndpoint* Pointer to active DDS endpoint, or nullptr if absent.
 */
const DdsEndpoint* DdsEndpointOf(const RouteInfo& r, bool mwcom_to_dds) noexcept {
    const auto& ep = mwcom_to_dds ? r.dds_dest : r.dds_source;
    return ep.has_value() ? &ep.value() : nullptr;
}

/**
 * @brief Extract pointer to the active mw::com endpoint from a route based on direction.
 *
 * @param r Route information structure.
 * @param mwcom_to_dds True for mwcom-to-DDS routes (returns mwcom_source),
 *                     false for DDS-to-mwcom routes (returns mwcom_dest).
 * @return const MwcomEndpoint* Pointer to active mw::com endpoint, or nullptr if absent.
 */
const MwcomEndpoint* MwcomEndpointOf(const RouteInfo& r, bool mwcom_to_dds) noexcept {
    const auto& ep = mwcom_to_dds ? r.mwcom_source : r.mwcom_dest;
    return ep.has_value() ? &ep.value() : nullptr;
}

/**
 * @brief Check whether a datatype ID exists within a list of TypeDefinition items.
 *
 * Performs a linear scan over registered type definitions to avoid node-based heap allocations.
 *
 * @param types Collection of parsed datatype definitions.
 * @param id Datatype ID string to verify.
 * @return true If the datatype ID is registered.
 * @return false Otherwise.
 */
bool IsKnownType(const std::vector<TypeDefinition>& types, const std::string& id) noexcept {
    return std::any_of(types.begin(), types.end(),
                       [&id](const TypeDefinition& t) { return t.id == id; });
}

/**
 * @brief Determine whether two DDS domain ID collections share any common domain ID.
 *
 * @param a First vector of domain IDs.
 * @param b Second vector of domain IDs.
 * @return true If at least one domain ID is present in both collections.
 * @return false If the domain ID sets are completely disjoint.
 */
bool DomainsOverlap(const std::vector<std::uint32_t>& a, const std::vector<std::uint32_t>& b) noexcept {
    return std::any_of(a.begin(), a.end(), [&b](std::uint32_t d) {
        return std::find(b.begin(), b.end(), d) != b.end();
    });
}


/**
 * @brief Extract DDS domain IDs from an endpoint JSON object.
 *
 * Inspects "domain_ids" key, strictly requiring a non-empty
 * JSON list of unique unsigned 32-bit integers. Scalar integers, empty lists,
 * non-integer elements, and duplicate domain IDs are rejected.
 *
 * @param endpoint_obj Endpoint JSON object (e.g. source or destination endpoint).
 * @return score::Result<std::vector<std::uint32_t>> Vector containing all identified DDS domain IDs, or DdsGwError.
 */
score::Result<std::vector<std::uint32_t>> ExtractDomainIds(const score::json::Object& endpoint_obj) {
    auto it = endpoint_obj.find("domain_ids");
    if (it == endpoint_obj.end()) {
        return score::MakeUnexpected(::dds::DdsGwError::MissingRequiredField,
                                     "Endpoint missing required 'domain_ids'");
    }

    auto list_res = it->second.As<score::json::List>();
    if (!list_res.has_value()) {
        return score::MakeUnexpected(::dds::DdsGwError::InvalidConfigurationFormat,
                                     "'domain_ids' must be a JSON list");
    }
    const auto& list = list_res.value().get();
    if (list.empty()) {
        return score::MakeUnexpected(::dds::DdsGwError::InvalidConfigurationValue,
                                     "'domain_ids' list cannot be empty; at least one domain ID is required");
    }

    std::vector<std::uint32_t> domain_ids;
    domain_ids.reserve(list.size());
    std::set<std::uint32_t> seen;

    for (const auto& item : list) {
        auto item_res = item.As<std::uint32_t>();
        if (!item_res.has_value()) {
            return score::MakeUnexpected(::dds::DdsGwError::InvalidConfigurationValue,
                                         "Domain ID in list must be a valid non-negative 32-bit integer");
        }
        const std::uint32_t id = item_res.value();
        if (!seen.insert(id).second) {
            return score::MakeUnexpected(::dds::DdsGwError::DuplicateConfigurationEntry,
                                         "Duplicate domain ID found in domain_ids list");
        }
        domain_ids.push_back(id);
    }

    return domain_ids;
}

/**
 * @brief Extract the DDS topic name string from an endpoint JSON object.
 *
 * Looks up the "topic_name" field within the provided endpoint object,
 * verifying that it is present, formatted as a string, and non-empty.
 *
 * @param endpoint_obj Endpoint JSON object.
 * @return score::Result<std::string> The extracted topic name, or DdsGwError.
 */
score::Result<std::string> ExtractTopicName(const score::json::Object& endpoint_obj) {
    auto it = endpoint_obj.find("topic_name");
    if (it == endpoint_obj.end()) {
        return score::MakeUnexpected(::dds::DdsGwError::MissingRequiredField,
                                     "Endpoint missing required 'topic_name'");
    }

    auto str = it->second.As<std::string>();
    if (!str.has_value()) {
        return score::MakeUnexpected(::dds::DdsGwError::InvalidConfigurationFormat,
                                     "Endpoint 'topic_name' must be a string");
    }

    if (str.value().get().empty()) {
        return score::MakeUnexpected(::dds::DdsGwError::InvalidConfigurationValue,
                                     "Endpoint 'topic_name' cannot be empty");
    }

    return str.value().get();

}

/**
 * @brief Route direction used to assign parsed endpoints to the appropriate RouteInfo fields.
 */
enum class RouteDirection : std::uint8_t {
    kMwcomToDds,
    kDdsToMwcom
};

/**
 * @brief DDS endpoint lookup helper for events and routes.
 *
 * Looks for "dds_endpoint" on the primary object (e.g. event object),
 * and then on the optional secondary object (e.g. parent route object).
 *
 * @param primary_obj Primary JSON object to inspect (e.g. event object).
 * @param fallback_obj Optional secondary JSON object (e.g. parent route object).
 * @return const score::json::Any* Pointer to DDS endpoint Any variant, or nullptr.
 */
const score::json::Any* FindDdsEndpoint(
    const score::json::Object& primary_obj,
    const score::json::Object* fallback_obj) {
    if (auto it = primary_obj.find("dds_endpoint"); it != primary_obj.end()) {
        return &it->second;
    }
    if (fallback_obj != nullptr) {
        if (auto it = fallback_obj->find("dds_endpoint"); it != fallback_obj->end()) {
            return &it->second;
        }
    }
    return nullptr;
}

/**
 * @brief Parse a directional route section (mwcomToDdsRoutes or ddsToMwcomRoutes) in hierarchical format.
 *
 * Each route entry must be a JSON object containing service/instance identification
 * and a non-empty "events" JSON list.
 *
 * @param root_obj Root configuration JSON object.
 * @param section_key Key name in root object ("mwcomToDdsRoutes" or "ddsToMwcomRoutes").
 * @param direction Direction of routes being parsed.
 * @param[out] out_routes Destination vector receiving parsed RouteInfo items.
 * @param[out] unique_domain_ids Set accumulating all referenced DDS domain IDs.
 * @return score::Result<void> Success, or specific DdsGwError.
 */
score::Result<void> ParseRouteSection(
    const score::json::Object& root_obj,
    const char* section_key,
    RouteDirection direction,
    std::vector<RouteInfo>& out_routes,
    std::set<std::uint32_t>& unique_domain_ids) {
    auto it = root_obj.find(section_key);
    if (it == root_obj.end()) {
        return {};
    }

    auto list_res = it->second.As<score::json::List>();
    if (!list_res.has_value()) {
        return score::MakeUnexpected(::dds::DdsGwError::InvalidConfigurationFormat,
                                     "Route section must be a JSON list");
    }
    const auto& route_list = list_res.value().get();
    out_routes.reserve(route_list.size());

    for (const auto& item : route_list) {
        auto route_obj_res = item.As<score::json::Object>();
        if (!route_obj_res.has_value()) {
            return score::MakeUnexpected(::dds::DdsGwError::InvalidConfigurationFormat,
                                         "Route entry must be a JSON object");
        }
        const auto& route_obj = route_obj_res.value().get();

        auto events_it = route_obj.find("events");
        if (events_it == route_obj.end()) {
            return score::MakeUnexpected(::dds::DdsGwError::MissingRequiredField,
                                         "Route entry missing required 'events' list");
        }

        auto inst_spec_it = route_obj.find("instance_specifier");
        if (inst_spec_it == route_obj.end()) {
            return score::MakeUnexpected(::dds::DdsGwError::MissingRequiredField,
                                         "Route entry missing required 'instance_specifier'");
        }
        auto inst_spec_res = inst_spec_it->second.As<std::string>();
        if (!inst_spec_res.has_value() || inst_spec_res.value().get().empty()) {
            return score::MakeUnexpected(::dds::DdsGwError::InvalidConfigurationValue,
                                         "Route entry 'instance_specifier' must be a non-empty string");
        }
        const std::string inst_spec = inst_spec_res.value().get();

        auto s_id_it = route_obj.find("service_id");
        if (s_id_it == route_obj.end()) {
            return score::MakeUnexpected(::dds::DdsGwError::MissingRequiredField,
                                         "Route entry missing required 'service_id'");
        }
        auto s_id_res = s_id_it->second.As<std::uint16_t>();
        if (!s_id_res.has_value()) {
            return score::MakeUnexpected(::dds::DdsGwError::InvalidConfigurationValue,
                                         "Route entry 'service_id' must be a valid 16-bit integer");
        }
        const std::uint16_t s_id = s_id_res.value();

        auto i_id_it = route_obj.find("instance_id");
        if (i_id_it == route_obj.end()) {
            return score::MakeUnexpected(::dds::DdsGwError::MissingRequiredField,
                                         "Route entry missing required 'instance_id'");
        }
        auto i_id_res = i_id_it->second.As<std::uint16_t>();
        if (!i_id_res.has_value()) {
            return score::MakeUnexpected(::dds::DdsGwError::InvalidConfigurationValue,
                                         "Route entry 'instance_id' must be a valid 16-bit integer");
        }
        const std::uint16_t i_id = i_id_res.value();

        auto events_list_res = events_it->second.As<score::json::List>();
        if (!events_list_res.has_value()) {
            return score::MakeUnexpected(::dds::DdsGwError::InvalidConfigurationFormat,
                                         "'events' field must be a JSON list");
        }
        const auto& events_list = events_list_res.value().get();
        if (events_list.empty()) {
            return score::MakeUnexpected(::dds::DdsGwError::InvalidConfigurationValue,
                                         "'events' list cannot be empty; at least one event is required");
        }

        for (const auto& ev_item : events_list) {
            auto ev_obj_res = ev_item.As<score::json::Object>();
            if (!ev_obj_res.has_value()) {
                return score::MakeUnexpected(::dds::DdsGwError::InvalidConfigurationFormat,
                                             "Event entry in 'events' must be a JSON object");
            }
            const auto& ev_obj = ev_obj_res.value().get();

            RouteInfo route{};
            route.service.service_id = s_id;
            route.service.instance_id = i_id;

            auto ev_id_it = ev_obj.find("event_id");
            if (ev_id_it == ev_obj.end()) {
                return score::MakeUnexpected(::dds::DdsGwError::MissingRequiredField,
                                             "Event entry missing required 'event_id'");
            }
            auto ev_id_res = ev_id_it->second.As<std::uint16_t>();
            if (!ev_id_res.has_value()) {
                return score::MakeUnexpected(::dds::DdsGwError::InvalidConfigurationValue,
                                             "Event entry 'event_id' must be a valid 16-bit integer");
            }
            route.event_id = ev_id_res.value();

            auto ev_name_it = ev_obj.find("event_name");
            if (ev_name_it == ev_obj.end()) {
                return score::MakeUnexpected(::dds::DdsGwError::MissingRequiredField,
                                             "Event entry missing required 'event_name'");
            }
            auto ev_name_res = ev_name_it->second.As<std::string>();
            if (!ev_name_res.has_value() || ev_name_res.value().get().empty()) {
                return score::MakeUnexpected(::dds::DdsGwError::InvalidConfigurationValue,
                                             "Event entry 'event_name' must be a non-empty string");
            }
            std::string ev_name = ev_name_res.value().get();

            auto dt_id_it = ev_obj.find("data_type_id");
            if (dt_id_it == ev_obj.end()) {
                return score::MakeUnexpected(::dds::DdsGwError::MissingRequiredField,
                                             "Event entry missing required 'data_type_id'");
            }
            auto dt_id_res = dt_id_it->second.As<std::string>();
            if (!dt_id_res.has_value() || dt_id_res.value().get().empty()) {
                return score::MakeUnexpected(::dds::DdsGwError::InvalidConfigurationValue,
                                             "Event entry 'data_type_id' must be a non-empty string");
            }
            route.data_type_id = dt_id_res.value().get();

            if (auto f = ev_obj.find("queue_depth"); f != ev_obj.end()) {
                auto u = f->second.As<std::uint32_t>();
                if (!u.has_value()) {
                    return score::MakeUnexpected(::dds::DdsGwError::InvalidConfigurationValue,
                                                 "Event entry 'queue_depth' must be a valid unsigned integer");
                }
                if (u.value() == 0) {
                    return score::MakeUnexpected(::dds::DdsGwError::InvalidConfigurationValue,
                                                 "Event entry 'queue_depth' cannot be zero");
                }
                route.queue_depth = u.value();
            }

            const score::json::Any* dds_any = FindDdsEndpoint(ev_obj, &route_obj);
            if (dds_any == nullptr) {
                return score::MakeUnexpected(::dds::DdsGwError::MissingRequiredField,
                                             "Event entry missing required DDS endpoint");
            }
            auto dds_obj_res = dds_any->As<score::json::Object>();
            if (!dds_obj_res.has_value()) {
                return score::MakeUnexpected(::dds::DdsGwError::InvalidConfigurationFormat,
                                             "DDS endpoint must be a JSON object");
            }
            const auto& dds_obj = dds_obj_res.value().get();
            auto domain_ids_res = ExtractDomainIds(dds_obj);
            if (!domain_ids_res.has_value()) {
                return score::Unexpected{domain_ids_res.error()};
            }
            auto domain_ids = std::move(domain_ids_res).value();
            auto topic_name_res = ExtractTopicName(dds_obj);
            if (!topic_name_res.has_value()) {
                return score::Unexpected{topic_name_res.error()};
            }
            auto topic_name = std::move(topic_name_res).value();
            for (std::uint32_t d : domain_ids) {
                unique_domain_ids.insert(d);
            }
            DdsEndpoint dds_ep{std::move(domain_ids), std::move(topic_name)};
            if (direction == RouteDirection::kMwcomToDds) {
                route.dds_dest = std::move(dds_ep);
            } else {
                route.dds_source = std::move(dds_ep);
            }

            MwcomEndpoint mwcom_ep{inst_spec, std::move(ev_name)};
            if (direction == RouteDirection::kMwcomToDds) {
                route.mwcom_source = std::move(mwcom_ep);
            } else {
                route.mwcom_dest = std::move(mwcom_ep);
            }

            out_routes.push_back(std::move(route));
        }
    }

    return {};
}

} // namespace

/**
 * @brief Parse and validate the complete gateway configuration from JSON.
 *
 * Orchestrates the six-stage configuration lifecycle:
 *   1. ParseTransport: Extracts local provider identity and inter-daemon IPC parameters.
 *   2. ParseTypes: Reads and validates DDS datatype definitions.
 *   3. ParseRoutes: Parses both mwcom-to-DDS and DDS-to-mwcom directional routes.
 *   4. BuildServiceGroups: Groups routes into local and remote ServiceGroup structures.
 *   5. Validate: Verifies structural constraints, endpoint mappings, and identity uniqueness.
 *   6. BuildCapacity: Computes configuration-derived RuntimeCapacity using checked arithmetic.
 *
 * @param root Parsed JSON document root holding the configuration object.
 * @return score::Result<ParsedGatewayConfiguration> Aggregated configuration and capacity on success,
 *         or an unexpected DdsGwError code upon parsing or validation failure.
 */
score::Result<ParsedGatewayConfiguration> ConfigParser::Parse(score::json::Any& root) {
    auto obj_res = root.As<score::json::Object>();
    if (!obj_res.has_value()) {
        return score::MakeUnexpected(::dds::DdsGwError::InvalidConfigurationFormat,
                                     "Root configuration must be a JSON object");
    }

    ParsedGatewayConfiguration result{};
    ParsedConfig& config = result.config;

    auto res = ParseTransport(root, config);
    if (!res.has_value()) {
        return score::Unexpected{res.error()};
    }

    res = ParseTypes(root, config);
    if (!res.has_value()) {
        return score::Unexpected{res.error()};
    }

    res = ParseRoutes(root, config);
    if (!res.has_value()) {
        return score::Unexpected{res.error()};
    }

    res = ParseExplicitServiceDiscovery(root, config);
    if (!res.has_value()) {
        return score::Unexpected{res.error()};
    }

    res = BuildServiceGroups(config);
    if (!res.has_value()) {
        return score::Unexpected{res.error()};
    }

    res = Validate(config);
    if (!res.has_value()) {
        return score::Unexpected{res.error()};
    }

    res = BuildCapacity(config, result.capacity);
    if (!res.has_value()) {
        return score::Unexpected{res.error()};
    }

    return result;
}

/**
 * @brief Parse transport and inter-process communication settings.
 *
 * Reads the top-level "provider_id" and assigns
 * local provider ID. Reads the "ipc" configuration block to populate TransportConfig
 * attributes including channel name, max message size, slot count/size, and shared memory paths.
 *
 * @param root JSON configuration root.
 * @param[out] config Destination configuration structure receiving transport settings.
 * @return score::Result<void> Success, or DdsGwError if root is invalid.
 */
score::Result<void> ConfigParser::ParseTransport(score::json::Any& root, ParsedConfig& config) {
    auto obj_res = root.As<score::json::Object>();
    const auto& root_obj = obj_res.value().get();

    auto pid_res = ReadRequiredProviderId(root_obj);
    if (!pid_res.has_value()) {
        return score::Unexpected(pid_res.error());
    }
    config.local_provider_id = pid_res.value();

    if (auto ipc_it = root_obj.find("ipc"); ipc_it != root_obj.end()) {
        auto ipc_res = ipc_it->second.As<score::json::Object>();
        if (!ipc_res.has_value()) {
            return score::MakeUnexpected(::dds::DdsGwError::InvalidConfigurationFormat,
                                         "'ipc' must be a JSON object");
        }
        const auto& ipc_obj = ipc_res.value().get();

        auto r1 = ReadOptionalString(ipc_obj, "channel_name", config.transport.channel_name,
                                     "'ipc.channel_name' must be a string",
                                     "'ipc.channel_name' cannot be empty");
        if (!r1.has_value()) { return score::Unexpected(r1.error()); }

        auto r2 = ReadOptionalPositiveSize(ipc_obj, "max_ipc_message_bytes",
                                           config.transport.max_ipc_message_bytes,
                                           "'ipc.max_ipc_message_bytes' must be a valid unsigned integer",
                                           "'ipc.max_ipc_message_bytes' must be greater than zero");
        if (!r2.has_value()) { return score::Unexpected(r2.error()); }

        auto r3 = ReadOptionalPositiveSize(ipc_obj, "min_slots_per_service",
                                           config.transport.min_slots_per_service,
                                           "'ipc.min_slots_per_service' must be a valid unsigned integer",
                                           "'ipc.min_slots_per_service' must be greater than zero");
        if (!r3.has_value()) { return score::Unexpected{r3.error()}; }

        auto r4 = ReadOptionalPositiveSize(ipc_obj, "max_slots_per_service",
                                           config.transport.max_slots_per_service,
                                           "'ipc.max_slots_per_service' must be a valid unsigned integer",
                                           "'ipc.max_slots_per_service' must be greater than zero");
        if (!r4.has_value()) { return score::Unexpected{r4.error()}; }

        auto r5 = ReadOptionalPositiveSize(ipc_obj, "max_total_shm_bytes",
                                           config.transport.max_total_shm_bytes,
                                           "'ipc.max_total_shm_bytes' must be a valid unsigned integer",
                                           "'ipc.max_total_shm_bytes' must be greater than zero");
        if (!r5.has_value()) { return score::Unexpected{r5.error()}; }
    }

    // ---- validate the final values (including defaults) ----
    if (HasWhitespace(config.transport.channel_name)) {
        return score::MakeUnexpected(::dds::DdsGwError::InvalidConfigurationValue,
                                     "'ipc.channel_name' must not contain whitespace");
    }
    if (config.transport.max_ipc_message_bytes == 0U) {
        return score::MakeUnexpected(::dds::DdsGwError::InvalidConfigurationValue,
                                     "ipc max_ipc_message_bytes must be greater than zero");
    }
    if (config.transport.min_slots_per_service == 0U) {
        return score::MakeUnexpected(::dds::DdsGwError::InvalidConfigurationValue,
                                     "ipc min_slots_per_service must be greater than zero");
    }
    if (config.transport.min_slots_per_service > config.transport.max_slots_per_service) {
        return score::MakeUnexpected(::dds::DdsGwError::InvalidConfigurationValue,
                                     "ipc min_slots_per_service cannot be greater than max_slots_per_service");
    }
    return {};
}

/**
 * @brief Parse and validate all datatype definitions.
 *
 * Processes each entry in the "dataTypes" array:
 *   - Pre-allocates data_types capacity using reserve() to prevent heap reallocation churn.
 *   - Extracts type ID, DDS type name, default representation, and definition.
 *   - Converts representation strings ("XCDR1", "XCDR2", "PL_CDR") into DataRepresentation enums.
 *   - Serializes nested typeDefinition schemas into JSON strings for downstream dynamic compilation.
 *   - Rejects duplicate type IDs, invalid representations, or missing required attributes.
 *
 * @param root JSON configuration root.
 * @param[out] config Destination configuration receiving parsed TypeDefinition items.
 * @return score::Result<void> Success, or DdsGwError.
 */
score::Result<void> ConfigParser::ParseTypes(score::json::Any& root, ParsedConfig& config) {
    auto obj_res = root.As<score::json::Object>();
    const auto& root_obj = obj_res.value().get();

    auto it = root_obj.find("dataTypes");
    if (it == root_obj.end()) {
        return score::MakeUnexpected(::dds::DdsGwError::MissingRequiredField,
                                     "Configuration missing required 'dataTypes' section");
    }

    auto list_res = it->second.As<score::json::List>();
    if (!list_res.has_value()) {
        return score::MakeUnexpected(::dds::DdsGwError::InvalidConfigurationFormat,
                                     "'dataTypes' must be a JSON list");
    }
    const auto& type_list = list_res.value().get();

    // Pre-reserve vector capacity
    config.data_types.reserve(type_list.size());

    score::json::JsonWriter writer;
    for (const auto& item : type_list) {
        auto type_obj_res = item.As<score::json::Object>();
        if (!type_obj_res.has_value()) {
            return score::MakeUnexpected(::dds::DdsGwError::InvalidConfigurationFormat,
                                         "dataTypes item must be a JSON object");
        }
        const auto& type_obj = type_obj_res.value().get();

        auto datatype_id_field = type_obj.find("id");
        if (datatype_id_field == type_obj.end()) {
            return score::MakeUnexpected(::dds::DdsGwError::MissingRequiredField,
                                         "dataTypes item missing required 'id' field");
        }
        auto id_res = datatype_id_field->second.As<std::string>();
        if (!id_res.has_value() || id_res.value().get().empty()) {
            return score::MakeUnexpected(::dds::DdsGwError::InvalidConfigurationValue,
                                         "dataTypes item 'id' must be a non-empty string");
        }
        std::string type_id = id_res.value().get();

        // Reject duplicate type IDs using linear search without node allocations
        const bool duplicate = std::any_of(config.data_types.begin(), config.data_types.end(),
            [&type_id](const TypeDefinition& existing) {
                return existing.id == type_id;
            });
        if (duplicate) {
            return score::MakeUnexpected(::dds::DdsGwError::DuplicateConfigurationEntry,
                                         "Duplicate type definition id in 'dataTypes'");
        }

        auto dds_name_field = type_obj.find("dds_type_name");
        if (dds_name_field == type_obj.end()) {
            return score::MakeUnexpected(::dds::DdsGwError::MissingRequiredField,
                                         "dataTypes item missing required 'dds_type_name' field");
        }
        auto dds_name_res = dds_name_field->second.As<std::string>();
        if (!dds_name_res.has_value() || dds_name_res.value().get().empty()) {
            return score::MakeUnexpected(::dds::DdsGwError::InvalidConfigurationValue,
                                         "dataTypes item 'dds_type_name' must be a non-empty string");
        }
        std::string dds_type_name = dds_name_res.value().get();

        const bool duplicate_dds_name = std::any_of(config.data_types.begin(), config.data_types.end(),
            [&dds_type_name](const TypeDefinition& existing) {
                return existing.dds_type_name == dds_type_name;
            });
        if (duplicate_dds_name) {
            return score::MakeUnexpected(::dds::DdsGwError::DuplicateConfigurationEntry,
                                         "Duplicate 'dds_type_name' found in 'dataTypes'");
        }

        auto rep_it = type_obj.find("default_representation");
        if (rep_it == type_obj.end()) {
            return score::MakeUnexpected(::dds::DdsGwError::MissingRequiredField,
                                         "dataTypes item missing required 'default_representation' field");
        }
        auto rep_res = rep_it->second.As<std::string>();
        if (!rep_res.has_value()) {
            return score::MakeUnexpected(::dds::DdsGwError::InvalidConfigurationValue,
                                         "dataTypes item 'default_representation' must be a string");
        }
        const std::string rep_str = rep_res.value().get();

        dds::DataRepresentation rep{dds::DataRepresentation::kXcdr1};
        if (rep_str == "XCDR1") {
            rep = dds::DataRepresentation::kXcdr1;
        } else if (rep_str == "XCDR2") {
            rep = dds::DataRepresentation::kXcdr2;
        }  else {
            return score::MakeUnexpected(::dds::DdsGwError::InvalidConfigurationValue,
                                         "Unsupported default_representation; must be XCDR1 or XCDR2");
        }

        auto def_it = type_obj.find("typeDefinition");
        if (def_it == type_obj.end()) {
            return score::MakeUnexpected(::dds::DdsGwError::MissingRequiredField,
                                         "dataTypes item missing required 'typeDefinition' field");
        }

        auto definition_list = def_it->second.As<score::json::List>();
        if (!definition_list.has_value()) {
            return score::MakeUnexpected(::dds::DdsGwError::InvalidConfigurationFormat,
                                         "'typeDefinition' must be a JSON list");
        }
        if (definition_list.value().get().empty()) {
            return score::MakeUnexpected(::dds::DdsGwError::InvalidConfigurationValue,
                                         "'typeDefinition' must not be empty");
        }

        auto def_res = writer.ToBuffer(def_it->second);
        if (!def_res.has_value() || def_res.value().empty()) {
            return score::MakeUnexpected(::dds::DdsGwError::InvalidConfigurationFormat,
                                         "Failed to serialize 'typeDefinition' to valid JSON");
        }
        std::string definition = std::move(def_res).value();

        TypeDefinition type_def{};
        type_def.id = std::move(type_id);
        type_def.dds_type_name = std::move(dds_type_name);
        type_def.default_representation = rep;
        type_def.definition = std::move(definition);

        config.data_types.push_back(std::move(type_def));
    }

    return {};
}

/**
 * @brief Parse directional communication routes and register active DDS domains.
 *
 * Reads "mwcomToDdsRoutes" and "ddsToMwcomRoutes" arrays supporting hierarchical
 * schema, unified "dds_endpoint", and pre-reserves storage capacities.
 *
 * @param root JSON configuration root.
 * @param[out] config Destination configuration structure receiving parsed routes and domain IDs.
 * @return score::Result<void> Success, or DdsGwError.
 */
score::Result<void> ConfigParser::ParseRoutes(score::json::Any& root, ParsedConfig& config) {
    auto obj_res = root.As<score::json::Object>();
    const auto& root_obj = obj_res.value().get();

    // 1. Parse mwcomToDdsRoutes
    auto mw_res = ParseRouteSection(root_obj, "mwcomToDdsRoutes", RouteDirection::kMwcomToDds,
                                    config.mwcom_to_dds_routes, config.unique_domain_ids);
    if (!mw_res.has_value()) {
        return mw_res;
    }

    // 2. Parse ddsToMwcomRoutes
    auto dds_res = ParseRouteSection(root_obj, "ddsToMwcomRoutes", RouteDirection::kDdsToMwcom,
                                     config.dds_to_mwcom_routes, config.unique_domain_ids);
    if (!dds_res.has_value()) {
        return dds_res;
    }

    return {};
}

/**
 * @brief Parse the optional explicit service discovery section.
 *
 * Sourced from "explicitServiceDiscovery":
 * {
 *   "enabled": true,
 *   "admin_topics": [
 *     { "domain_id": 0, "admin_topic": "admin/domain0/service_discovery" }
 *   ]
 * }
 *
 * @param root JSON configuration root.
 * @param[out] config Destination configuration structure receiving the explicit service discovery settings.
 * @return score::Result<void> Success, or DdsGwError.
 */
score::Result<void> ConfigParser::ParseExplicitServiceDiscovery(score::json::Any& root, ParsedConfig& config) {
    auto obj_res = root.As<score::json::Object>();
    if (!obj_res.has_value()) {
        return score::MakeUnexpected(::dds::DdsGwError::InvalidConfigurationFormat,
                                     "Root configuration must be a JSON object");
    }
    const auto& root_obj = obj_res.value().get();

    auto it = root_obj.find("explicitServiceDiscovery");
    if (it == root_obj.end()) {
        config.explicit_service_discovery = std::nullopt;
        return {};
    }

    auto esd_res = it->second.As<score::json::Object>();
    if (!esd_res.has_value()) {
        return score::MakeUnexpected(::dds::DdsGwError::InvalidConfigurationFormat,
                                     "'explicitServiceDiscovery' must be a JSON object");
    }
    const auto& esd_obj = esd_res.value().get();

    ExplicitServiceDiscoveryConfig esd_config{};

    auto enabled_it = esd_obj.find("enabled");
    if (enabled_it != esd_obj.end()) {
        auto b = enabled_it->second.As<bool>();
        if (!b.has_value()) {
            return score::MakeUnexpected(::dds::DdsGwError::InvalidConfigurationValue,
                                         "'enabled' in 'explicitServiceDiscovery' must be a boolean");
        }
        esd_config.enabled = b.value();
    }

    auto topics_it = esd_obj.find("admin_topics");
    if (topics_it != esd_obj.end()) {
        auto list_res = topics_it->second.As<score::json::List>();
        if (!list_res.has_value()) {
            return score::MakeUnexpected(::dds::DdsGwError::InvalidConfigurationFormat,
                                         "'admin_topics' must be a JSON list");
        }
        const auto& list = list_res.value().get();

        std::set<std::uint32_t> seen_domains;
        for (const auto& item_any : list) {
            auto item_res = item_any.As<score::json::Object>();
            if (!item_res.has_value()) {
                return score::MakeUnexpected(::dds::DdsGwError::InvalidConfigurationFormat,
                                             "Each entry in 'admin_topics' must be a JSON object");
            }
            const auto& item_obj = item_res.value().get();

            auto domain_it = item_obj.find("domain_id");
            if (domain_it == item_obj.end()) {
                return score::MakeUnexpected(::dds::DdsGwError::MissingRequiredField,
                                             "'admin_topics' entry missing required 'domain_id'");
            }
            auto domain_id_res = domain_it->second.As<std::uint32_t>();
            if (!domain_id_res.has_value()) {
                return score::MakeUnexpected(::dds::DdsGwError::InvalidConfigurationValue,
                                             "'domain_id' must be an unsigned integer");
            }
            std::uint32_t domain_id = domain_id_res.value();
            if (!seen_domains.insert(domain_id).second) {
                return score::MakeUnexpected(::dds::DdsGwError::InvalidConfigurationValue,
                                             "Duplicate domain_id found in 'admin_topics'");
            }

            std::string admin_topic;
            auto topic_it = item_obj.find("admin_topic");
            if (topic_it != item_obj.end()) {
                auto s = topic_it->second.As<std::string>();
                if (!s.has_value()) {
                    return score::MakeUnexpected(::dds::DdsGwError::InvalidConfigurationValue,
                                                 "'admin_topic' must be a string");
                }
                admin_topic = s.value().get();
            }

            if (esd_config.enabled && admin_topic.empty()) {
                return score::MakeUnexpected(::dds::DdsGwError::InvalidConfigurationValue,
                                             "'admin_topic' cannot be empty when explicitServiceDiscovery is enabled");
            }

            esd_config.admin_topics.push_back(AdminTopicInfo{domain_id, std::move(admin_topic)});
        }

        std::sort(esd_config.admin_topics.begin(), esd_config.admin_topics.end(),
                  [](const AdminTopicInfo& a, const AdminTopicInfo& b) {
                      return a.domain_id < b.domain_id;
                  });
    }

    config.explicit_service_discovery = std::move(esd_config);
    return {};
}

namespace {

/**
 * @brief Aggregate directional routes into service groups for a single direction.
 *
 * Validates endpoint existence, non-empty fields, queue depth, and route index bounds.
 * Deduplicates service groups by ServiceKey and event groups by event_id, verifying that
 * repeated service definitions and event definitions have matching specifiers, names,
 * datatype IDs, and queue depths.
 *
 * @tparam EndpointSelector Callable extracting an optional MwcomEndpoint from RouteInfo.
 * @param routes Vector of directional routes to aggregate.
 * @param[out] groups Destination vector receiving aggregated ServiceGroup structures.
 * @param expected_provider_id Optional expected remote provider ID for remote services.
 * @param get_endpoint Callable extracting a pointer to MwcomEndpoint from a RouteInfo.
 * @return score::Result<void> Success, or DdsGwError::BadParameter on validation or conflict error.
 */
template <typename EndpointSelector>
score::Result<void> BuildGroupsForDirection(
    const std::vector<RouteInfo>& routes,
    std::vector<ServiceGroup>& groups,
    const std::optional<service::ProviderId> expected_provider_id,
    EndpointSelector get_endpoint) {
    using RouteIndex = service::RouteIndex;

    static_assert(
        std::is_integral_v<RouteIndex> &&
        !std::is_same_v<RouteIndex, bool>,
        "RouteIndex must be an integral type");

    groups.clear();

    if (!routes.empty() &&
        static_cast<std::uintmax_t>(routes.size() - 1U) >
            static_cast<std::uintmax_t>(
                std::numeric_limits<RouteIndex>::max())) {
        return score::MakeUnexpected(
            ::dds::DdsGwError::BadParameter);
    }

    groups.reserve(routes.size());

    for (std::size_t i = 0; i < routes.size(); ++i) {
        const auto& route = routes[i];
        const auto* endpoint = get_endpoint(route);

        if (endpoint == nullptr) {
            return score::MakeUnexpected(
                ::dds::DdsGwError::MissingRequiredField,
                "Route missing required mwcom endpoint");
        }

        if (endpoint->instance_specifier.empty() ||
            endpoint->event_name.empty() ||
            route.data_type_id.empty() ||
            route.queue_depth == 0U) {
            return score::MakeUnexpected(
                ::dds::DdsGwError::BadParameter);
        }

        auto service_it = std::find_if(
            groups.begin(),
            groups.end(),
            [&route](const ServiceGroup& group) {
                return group.key.service_id ==
                           route.service.service_id &&
                       group.key.instance_id ==
                           route.service.instance_id;
            });

        if (service_it == groups.end()) {
            ServiceGroup group{};

            group.key = route.service;
            group.instance_specifier =
                endpoint->instance_specifier;
            group.expected_provider_id =
                expected_provider_id;

            groups.push_back(std::move(group));
            service_it = std::prev(groups.end());
        } else if (service_it->instance_specifier !=
                   endpoint->instance_specifier) {
            return score::MakeUnexpected(
                ::dds::DdsGwError::BadParameter);
        }

        auto event_it = std::find_if(
            service_it->events.begin(),
            service_it->events.end(),
            [&route](const EventGroup& event) {
                return event.event_id == route.event_id;
            });

        if (event_it == service_it->events.end()) {
            EventGroup event{};

            event.event_id = route.event_id;
            event.event_name = endpoint->event_name;
            event.data_type_id = route.data_type_id;
            event.queue_depth = route.queue_depth;

            service_it->events.push_back(std::move(event));
            event_it = std::prev(service_it->events.end());
        } else if (event_it->event_name != endpoint->event_name ||
                   event_it->data_type_id != route.data_type_id ||
                   event_it->queue_depth != route.queue_depth) {
            return score::MakeUnexpected(
                ::dds::DdsGwError::BadParameter);
        }

        event_it->route_indices.push_back(
            static_cast<RouteIndex>(i));
    }

    return {};
}

} // namespace

/**
 * @brief Aggregate directional routes into local and remote service groups.
 *
 * Groups routes by ServiceKey (service_id, instance_id):
 *   - Pre-reserves service group vectors to avoid reallocations.
 *   - For local services (mwcom -> DDS), aggregates EventGroup definitions and links route indices.
 *   - For remote services (DDS -> mwcom), aggregates EventGroup definitions, assigns expected remote
 *     provider identity (e.g. DDSD), and links route indices.
 * Verifies that events sharing an ID maintain consistent datatype IDs.
 *
 * @param[in,out] config Configuration structure whose routes are converted to service groups.
 * @return score::Result<void> Success, or DdsGwError::BadParameter on event datatype conflicts.
 */
score::Result<void> ConfigParser::BuildServiceGroups(ParsedConfig& config) {
    //need to check later if this is correct, but for now, we will assume that the remote provider ID is the other one of the two known IDs
    const service::ProviderId remote_pid =
        (config.local_provider_id == kDefaultGatewaydProviderId)
            ? kDefaultDdsdProviderId
            : kDefaultGatewaydProviderId;

    auto result = BuildGroupsForDirection(
        config.mwcom_to_dds_routes,
        config.local_services,
        std::nullopt,
        [](const RouteInfo& route) {
            return route.mwcom_source
                ? &route.mwcom_source.value()
                : nullptr;
        });

    if (!result.has_value()) {
        return result;
    }

    return BuildGroupsForDirection(
        config.dds_to_mwcom_routes,
        config.remote_services,
        std::optional<service::ProviderId>{remote_pid},
        [](const RouteInfo& route) {
            return route.mwcom_dest
                ? &route.mwcom_dest.value()
                : nullptr;
        });
}

/**
 * @brief Generate unique SOCom service discovery connector identities.
 *
 * Constructs SdKey items (provider_id, service_id, instance_id):
 *   - mw_to_dds_keys: Local services offered by gatewayd to ddsd.
 *   - dds_to_mw_keys: Remote services consumed by gatewayd from ddsd.
 * Note that local and remote service groups are already guaranteed unique
 * by ServiceKey from BuildServiceGroups.
 *
 * @param[in,out] config Configuration structure receiving unique transport keys.
 * @return score::Result<void> Success, or DdsGwError::BadParameter if expected_provider_id is missing.
 */
score::Result<void> ConfigParser::BuildTransportKeys(ParsedConfig& config) {
    for (const auto& sg : config.remote_services) {
        if (!sg.expected_provider_id.has_value()) {
            return score::MakeUnexpected(::dds::DdsGwError::BadParameter);
        }
    }
    return {};
}

/**
 * @brief Validate directional route definitions and collect unique DDS domain IDs.
 *
 * Enforces directional invariants for each route:
 *   - Route must contain valid mw::com and DDS endpoints for its direction.
 *   - Route must not contain endpoints configured for the opposing direction.
 *   - Referenced data_type_id must exist in parsed dataTypes definitions.
 *   - No duplicate routes mapping the same event and DDS topic with overlapping domain IDs.
 *
 * @param routes Vector of directional routes to validate.
 * @param mwcom_to_dds Direction flag (true for mwcom-to-DDS, false for DDS-to-mwcom).
 * @param types Parsed datatype definitions for datatype reference validation.
 * @param[out] seen_domains Set accumulating all referenced DDS domain IDs.
 * @return score::Result<void> Success, or DdsGwError describing the validation failure.
 */
score::Result<void> ValidateRoutes(const std::vector<RouteInfo>& routes,
                                   const bool mwcom_to_dds,
                                   const std::vector<TypeDefinition>& types,
                                   std::set<std::uint32_t>& seen_domains) {
    for (std::size_t i = 0U; i < routes.size(); ++i) {
        const RouteInfo& route = routes[i];

        // direction: exactly the pair belonging to this direction
        const MwcomEndpoint* mw = MwcomEndpointOf(route, mwcom_to_dds);
        const DdsEndpoint* dds = DdsEndpointOf(route, mwcom_to_dds);
        if (mw == nullptr || dds == nullptr) {
            return score::MakeUnexpected(::dds::DdsGwError::MissingRequiredField,
                                         "Route is missing its mw::com or DDS endpoint for this direction");
        }
        const bool opposite_present = mwcom_to_dds
            ? (route.dds_source.has_value() || route.mwcom_dest.has_value())
            : (route.mwcom_source.has_value() || route.dds_dest.has_value());
        if (opposite_present) {
            return score::MakeUnexpected(::dds::DdsGwError::InvalidConfigurationFormat,
                                         "Route contains endpoints of the opposite direction");
        }

        // domain IDs (emptiness/duplicates are rejected by the parser)
        for (const std::uint32_t d : dds->domain_ids) {
            seen_domains.insert(d);
        }

        if (!IsKnownType(types, route.data_type_id)) {
            return score::MakeUnexpected(::dds::DdsGwError::InvalidConfigurationValue,
                                         "Route references an unknown data_type_id");
        }

        // same event routed to an overlapping DDS topic/domain twice
        for (std::size_t j = 0U; j < i; ++j) {
            const RouteInfo& other = routes[j];
            const DdsEndpoint* other_dds = DdsEndpointOf(other, mwcom_to_dds);
            if (other.service == route.service && other.event_id == route.event_id &&
                other_dds->topic_name == dds->topic_name &&
                DomainsOverlap(other_dds->domain_ids, dds->domain_ids)) {
                return score::MakeUnexpected(::dds::DdsGwError::DuplicateConfigurationEntry,
                                             "Duplicate route: same event and DDS topic/domain configured twice");
            }
        }
    }
    return {};
}

/**
 * @brief Validate aggregated service and event groupings for consistency and uniqueness.
 *
 * Enforces structural constraints:
 *   - Remote services must have a non-zero expected_provider_id distinct from local provider_id.
 *   - An instance_specifier must not be reused across multiple distinct ServiceKeys.
 *   - Event names within a service group must be unique.
 *   - Event route indices must be in bounds and point to route definitions whose attributes
 *     (service, event_id, data_type_id, queue_depth, event_name, instance_specifier) match.
 *
 * @param groups Aggregated service groups to validate.
 * @param routes Source route definitions referenced by the event groupings.
 * @param mwcom_to_dds Direction flag (true for local services, false for remote services).
 * @param local_provider_id Provider ID of the local daemon for remote PID conflict checking.
 * @return score::Result<void> Success, or DdsGwError describing the grouping inconsistency.
 */
score::Result<void> ValidateGroups(const std::vector<ServiceGroup>& groups,
                                   const std::vector<RouteInfo>& routes,
                                   const bool mwcom_to_dds,
                                   const service::ProviderId local_provider_id) {
    for (std::size_t i = 0U; i < groups.size(); ++i) {
        const ServiceGroup& sg = groups[i];

        if (!mwcom_to_dds) {
            // value_or(0) also covers "absent"; BuildTransportKeys guards the dereference
            const service::ProviderId pid = sg.expected_provider_id.value_or(0U);
            if (pid == 0U) {
                return score::MakeUnexpected(::dds::DdsGwError::InvalidConfigurationValue,
                                             "Remote expected_provider_id is zero");
            }
        }

        // one specifier must not map to several ServiceKeys (ServiceKey itself is unique by construction)
        for (std::size_t j = i + 1U; j < groups.size(); ++j) {
            if (sg.instance_specifier == groups[j].instance_specifier) {
                return score::MakeUnexpected(::dds::DdsGwError::DuplicateConfigurationEntry,
                                             "instance_specifier used by more than one ServiceKey");
            }
        }

        for (std::size_t ei = 0U; ei < sg.events.size(); ++ei) {
            const EventGroup& eg = sg.events[ei];

            for (std::size_t ej = ei + 1U; ej < sg.events.size(); ++ej) {
                if (eg.event_name == sg.events[ej].event_name) {  // event_id is unique by construction
                    return score::MakeUnexpected(::dds::DdsGwError::DuplicateConfigurationEntry,
                                                 "Duplicate event_name within a service");
                }
            }

            // route indices + the single detector for grouping conflicts
            for (const auto r_idx : eg.route_indices) {
                const std::size_t idx = static_cast<std::size_t>(r_idx);
                if (idx >= routes.size()) {
                    return score::MakeUnexpected(::dds::DdsGwError::InvalidConfigurationValue,
                                                 "Event group route index out of bounds");
                }
                const RouteInfo& r = routes[idx];
                const MwcomEndpoint* mw = MwcomEndpointOf(r, mwcom_to_dds);
                if (mw == nullptr) {
                    return score::MakeUnexpected(::dds::DdsGwError::MissingRequiredField,
                                                 "Referenced route has no mw::com endpoint");
                }
                if (!(r.service == sg.key) || r.event_id != eg.event_id ||
                    r.data_type_id != eg.data_type_id || r.queue_depth != eg.queue_depth ||
                    mw->event_name != eg.event_name || mw->instance_specifier != sg.instance_specifier) {
                    return score::MakeUnexpected(::dds::DdsGwError::InvalidConfigurationValue,
                                                 "Conflicting route definitions for one service/event "
                                                 "(instance_specifier, event_name, data_type_id or queue_depth differ)");
                }
            }
        }
    }
    return {};
}

/**
 * @brief Perform comprehensive structural validation on the parsed configuration.
 *
 * Validates:
 *   - Consistency of optional type_sizing entries against dataTypes definitions.
 *   - Presence of at least one route across either direction.
 *   - Directional route endpoint integrity, domain ID bounds, queue depth bounds, and uniqueness.
 *   - Concordance between collected route domain IDs and unique_domain_ids.
 *   - Invariance that the same DDS topic and domain does not carry conflicting data_type_ids.
 *   - Structural integrity and attribute consistency of local and remote service groupings.
 *
 * @param config Parsed configuration to validate.
 * @return score::Result<void> Success, or DdsGwError if any validation check fails.
 */
score::Result<void> ConfigParser::Validate(const ParsedConfig& config) const {

    if (!config.type_sizing.empty()) {
        if (config.type_sizing.size() != config.data_types.size()) {
            return score::MakeUnexpected(::dds::DdsGwError::InvalidConfigurationValue,
                                         "type_sizing size differs from data_types size");
        }
        for (std::size_t i = 0U; i < config.type_sizing.size(); ++i) {
            if (config.type_sizing[i].data_type_id != config.data_types[i].id) {
                return score::MakeUnexpected(::dds::DdsGwError::InvalidConfigurationValue,
                                             "type_sizing entry does not match data type order/id");
            }
        }
    }

    if (config.mwcom_to_dds_routes.empty() && config.dds_to_mwcom_routes.empty()) {
        return score::MakeUnexpected(::dds::DdsGwError::MissingRequiredField,
                                     "Configuration defines no routes in either direction");
    }

    std::set<std::uint32_t> seen_domains;
    auto res = ValidateRoutes(config.mwcom_to_dds_routes, true, config.data_types, seen_domains);
    if (!res.has_value()) { return res; }
    res = ValidateRoutes(config.dds_to_mwcom_routes, false, config.data_types, seen_domains);
    if (!res.has_value()) { return res; }

    if (seen_domains != config.unique_domain_ids) {
        return score::MakeUnexpected(::dds::DdsGwError::InvalidConfigurationValue,
                                     "unique_domain_ids does not match the domains used by routes");
    }

    // same (domain, topic) must not carry two different datatypes (unchanged from before)
    {
        std::vector<const RouteInfo*> all;
        all.reserve(config.mwcom_to_dds_routes.size() + config.dds_to_mwcom_routes.size());
        for (const auto& r : config.mwcom_to_dds_routes) { all.push_back(&r); }
        for (const auto& r : config.dds_to_mwcom_routes) { all.push_back(&r); }
        const auto endpoint_of = [](const RouteInfo* r) {
            return r->dds_dest.has_value() ? &r->dds_dest.value() : &r->dds_source.value();
        };
        for (std::size_t i = 0U; i < all.size(); ++i) {
            for (std::size_t j = i + 1U; j < all.size(); ++j) {
                const DdsEndpoint* a = endpoint_of(all[i]);
                const DdsEndpoint* b = endpoint_of(all[j]);
                if (a->topic_name == b->topic_name && all[i]->data_type_id != all[j]->data_type_id &&
                    DomainsOverlap(a->domain_ids, b->domain_ids)) {
                    return score::MakeUnexpected(::dds::DdsGwError::InvalidConfigurationValue,
                                                 "Same DDS topic/domain is used with different data_type_ids");
                }
            }
        }
    }

    res = ValidateGroups(config.local_services, config.mwcom_to_dds_routes, true, config.local_provider_id);
    if (!res.has_value()) { return res; }
    res = ValidateGroups(config.remote_services, config.dds_to_mwcom_routes, false, config.local_provider_id);
    if (!res.has_value()) { return res; }

    if (config.explicit_service_discovery.has_value() && config.explicit_service_discovery->enabled) {
        for (const auto domain_id : config.unique_domain_ids) {
            auto it = std::find_if(config.explicit_service_discovery->admin_topics.begin(),
                                   config.explicit_service_discovery->admin_topics.end(),
                                   [domain_id](const AdminTopicInfo& info) {
                                       return info.domain_id == domain_id;
                                   });
            if (it == config.explicit_service_discovery->admin_topics.end() || it->admin_topic.empty()) {
                return score::MakeUnexpected(::dds::DdsGwError::InvalidConfigurationValue,
                                             "explicitServiceDiscovery is enabled but no admin_topic configured for domain_id");
            }
        }
    }

    return {};
}

/**
 * @brief Compute and commit configuration-derived runtime capacities using checked arithmetic.
 *
 * Calculates sizing capacities for fixed-capacity runtime allocators:
 *   - local_services and remote_services counts.
 *   - local_events and remote_events counts.
 *   - mwcom_to_dds_routes and dds_to_mwcom_routes counts.
 *   - dds_domains count.
 *   - route_references total count across all event groups.
 *   - outgoing_sd_connectors and incoming_sd_connectors counts.
 * Maximum native and CDR sample sizes remain zero until BuildTypeRegistry executes.
 *
 * @param config Validated parsed configuration.
 * @param[out] capacity Destination runtime capacity structure updated atomically on success.
 * @return score::Result<void> Success, or DdsGwError::OutOfResources on arithmetic overflow.
 */
score::Result<void> ConfigParser::BuildCapacity(
    const ParsedConfig& config,
    runtime::RuntimeCapacity& capacity) const {

    std::size_t local_events_cnt = 0;
    for (const auto& s : config.local_services) {
        if (!CheckedAdd(local_events_cnt, s.events.size(), local_events_cnt)) {
            return score::MakeUnexpected(::dds::DdsGwError::OutOfResources,
                                         "Arithmetic overflow calculating local_events capacity");
        }
    }

    std::size_t remote_events_cnt = 0;
    for (const auto& s : config.remote_services) {
        if (!CheckedAdd(remote_events_cnt, s.events.size(), remote_events_cnt)) {
            return score::MakeUnexpected(::dds::DdsGwError::OutOfResources,
                                         "Arithmetic overflow calculating remote_events capacity");
        }
    }

    std::size_t route_refs_cnt = 0;
    for (const auto& s : config.local_services) {
        for (const auto& e : s.events) {
            if (!CheckedAdd(route_refs_cnt, e.route_indices.size(), route_refs_cnt)) {
                return score::MakeUnexpected(::dds::DdsGwError::OutOfResources,
                                             "Arithmetic overflow calculating route_references capacity");
            }
        }
    }
    for (const auto& s : config.remote_services) {
        for (const auto& e : s.events) {
            if (!CheckedAdd(route_refs_cnt, e.route_indices.size(), route_refs_cnt)) {
                return score::MakeUnexpected(::dds::DdsGwError::OutOfResources,
                                             "Arithmetic overflow calculating route_references capacity");
            }
        }
    }

    // Commit all checked fields atomically
    capacity.local_services = config.local_services.size();
    capacity.remote_services = config.remote_services.size();
    capacity.local_events = local_events_cnt;
    capacity.remote_events = remote_events_cnt;
    capacity.mwcom_to_dds_routes = config.mwcom_to_dds_routes.size();
    capacity.dds_to_mwcom_routes = config.dds_to_mwcom_routes.size();
    capacity.dds_domains = config.unique_domain_ids.size();
    capacity.route_references = route_refs_cnt;
    capacity.outgoing_sd_connectors = config.local_services.size();
    capacity.incoming_sd_connectors = config.remote_services.size();
    capacity.admin_topics = (config.explicit_service_discovery.has_value() &&
                             config.explicit_service_discovery->enabled)
                                ? config.unique_domain_ids.size()
                                : 0U;

    return {};
}

} // namespace dds_gateway::config
