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
#include <gtest/gtest.h>

#include "score/dds_gateway/include/configparser/ConfigParser.h"
#include "score/dds_gateway/include/error/DdsGwError.h"
#include "score/json/json_parser.h"

namespace dds_gateway::config::test {

TEST(ConfigParserTest, ParseReferenceGatewayConfigSuccess) {
    const std::string json_content = R"({
      "provider_id": 20001,
      "explicitServiceDiscovery": {
        "enabled": true,
        "admin_topics": [ { "domain_id": 0, "admin_topic": "admin/domain0/service_discovery" } ]
      },
      "ipc": {
        "channel_name": "dds_gateway_ipc",
        "max_ipc_message_bytes": 32768,
        "min_slots_per_service": 2,
        "max_slots_per_service": 256,
        "max_total_shm_bytes": 0
      },
      "dataTypes": [
        { "id": "DoorStatus", "dds_type_name": "com::example::DoorStatus", "default_representation": "XCDR1",
          "typeDefinition": [ { "name": "door_id", "kind": "uint8" }, { "name": "is_open", "kind": "bool" } ] },
        { "id": "WindowStatus", "dds_type_name": "com::example::WindowStatus", "default_representation": "XCDR1",
          "typeDefinition": [ { "name": "window_id", "kind": "uint8" }, { "name": "is_open", "kind": "bool" } ] }
      ],
      "mwcomToDdsRoutes": [
        { "instance_specifier": "app_a/DoorStatus", "service_id": 100, "instance_id": 1,
          "events": [ { "event_id": 1, "event_name": "DoorEvent", "data_type_id": "DoorStatus", "queue_depth": 1,
            "dds_endpoint": { "domain_ids": [0], "topic_name": "vehicle/door_status" } } ] }
      ]
    })";

    score::json::JsonParser json_parser;
    auto parse_res = json_parser.FromBuffer(json_content);
    ASSERT_TRUE(parse_res.has_value());
    auto root = std::move(parse_res).value();

    ConfigParser parser;
    auto result = parser.Parse(root);
    ASSERT_TRUE(result.has_value());

    const auto& parsed = result.value();
    const auto& cfg = parsed.config;
    const auto& cap = parsed.capacity;

    // Validate transport & provider ID
    EXPECT_EQ(cfg.local_provider_id, 20001U);
    EXPECT_EQ(cfg.transport.channel_name, "dds_gateway_ipc");
    EXPECT_EQ(cfg.transport.max_ipc_message_bytes, 32768U);
    EXPECT_EQ(cfg.transport.min_slots_per_service, 2U);
    EXPECT_EQ(cfg.transport.max_slots_per_service, 256U);
    EXPECT_EQ(cfg.transport.max_total_shm_bytes, 0U);

    // Validate data types
    ASSERT_EQ(cfg.data_types.size(), 2U);
    EXPECT_EQ(cfg.data_types[0].id, "DoorStatus");
    EXPECT_EQ(cfg.data_types[0].dds_type_name, "com::example::DoorStatus");
    EXPECT_EQ(cfg.data_types[0].default_representation, dds::DataRepresentation::kXcdr1);
    EXPECT_FALSE(cfg.data_types[0].definition.empty());

    EXPECT_EQ(cfg.data_types[1].id, "WindowStatus");
    EXPECT_EQ(cfg.data_types[1].dds_type_name, "com::example::WindowStatus");
    EXPECT_EQ(cfg.data_types[1].default_representation, dds::DataRepresentation::kXcdr1);
    EXPECT_FALSE(cfg.data_types[1].definition.empty());

    // Validate routes
    ASSERT_EQ(cfg.mwcom_to_dds_routes.size(), 1U);
    const auto& route = cfg.mwcom_to_dds_routes[0];
    EXPECT_EQ(route.service.service_id, 100U);
    EXPECT_EQ(route.service.instance_id, 1U);
    EXPECT_EQ(route.event_id, 1U);
    EXPECT_EQ(route.data_type_id, "DoorStatus");
    EXPECT_EQ(route.queue_depth, 1U);
    ASSERT_TRUE(route.mwcom_source.has_value());
    EXPECT_EQ(route.mwcom_source->instance_specifier, "app_a/DoorStatus");
    EXPECT_EQ(route.mwcom_source->event_name, "DoorEvent");
    ASSERT_TRUE(route.dds_dest.has_value());
    ASSERT_EQ(route.dds_dest->domain_ids.size(), 1U);
    EXPECT_EQ(route.dds_dest->domain_ids[0], 0);
    EXPECT_EQ(route.dds_dest->topic_name, "vehicle/door_status");

    // Validate unique domains
    EXPECT_EQ(cfg.unique_domain_ids.size(), 1U);
    EXPECT_EQ(cfg.unique_domain_ids.count(0), 1U);

    // Validate local services
    ASSERT_EQ(cfg.local_services.size(), 1U);
    const auto& s_grp = cfg.local_services[0];
    EXPECT_EQ(s_grp.key.service_id, 100U);
    EXPECT_EQ(s_grp.key.instance_id, 1U);
    EXPECT_EQ(s_grp.instance_specifier, "app_a/DoorStatus");
    ASSERT_EQ(s_grp.events.size(), 1U);
    const auto& e_grp = s_grp.events[0];
    EXPECT_EQ(e_grp.event_id, 1U);
    EXPECT_EQ(e_grp.event_name, "DoorEvent");
    EXPECT_EQ(e_grp.data_type_id, "DoorStatus");
    EXPECT_EQ(e_grp.queue_depth, 1U);
    ASSERT_EQ(e_grp.route_indices.size(), 1U);
    EXPECT_EQ(e_grp.route_indices[0], 0U);

    // Validate remote services
    EXPECT_TRUE(cfg.remote_services.empty());
    EXPECT_TRUE(cfg.dds_to_mwcom_routes.empty());

    // Validate local services
    ASSERT_EQ(cfg.local_services.size(), 1U);
    EXPECT_EQ(cfg.local_services[0].key.service_id, 100U);
    EXPECT_EQ(cfg.local_services[0].key.instance_id, 1U);
    EXPECT_TRUE(cfg.remote_services.empty());

    // Validate explicit service discovery
    ASSERT_TRUE(cfg.explicit_service_discovery.has_value());
    EXPECT_TRUE(cfg.explicit_service_discovery->enabled);
    ASSERT_EQ(cfg.explicit_service_discovery->admin_topics.size(), 1U);
    EXPECT_EQ(cfg.explicit_service_discovery->admin_topics[0].domain_id, 0U);
    EXPECT_EQ(cfg.explicit_service_discovery->admin_topics[0].admin_topic, "admin/domain0/service_discovery");

    // Validate RuntimeCapacity
    EXPECT_EQ(cap.local_services, 1U);
    EXPECT_EQ(cap.remote_services, 0U);
    EXPECT_EQ(cap.local_events, 1U);
    EXPECT_EQ(cap.remote_events, 0U);
    EXPECT_EQ(cap.mwcom_to_dds_routes, 1U);
    EXPECT_EQ(cap.dds_to_mwcom_routes, 0U);
    EXPECT_EQ(cap.dds_domains, 1U);
    EXPECT_EQ(cap.route_references, 1U);
    EXPECT_EQ(cap.outgoing_sd_connectors, 1U);
    EXPECT_EQ(cap.incoming_sd_connectors, 0U);
    EXPECT_EQ(cap.max_native_sample_bytes, 0U);
    EXPECT_EQ(cap.max_cdr_sample_bytes, 0U);
}

TEST(ConfigParserTest, ParseBidirectionalAndRemoteServiceSuccess) {
    const std::string json_content = R"({
      "provider_id": 20001,
      "ipc": {
        "channel_name": "dds_gateway_ipc",
        "max_ipc_message_bytes": 32768,
        "min_slots_per_service": 2,
        "max_slots_per_service": 256,
        "max_total_shm_bytes": 0
      },
      "dataTypes": [
        { "id": "DoorStatus", "dds_type_name": "com::example::DoorStatus", "default_representation": "XCDR2",
          "typeDefinition": [ { "name": "door_id", "kind": "uint8" } ] }
      ],
      "mwcomToDdsRoutes": [
        { "instance_specifier": "app_a/DoorStatus", "service_id": 100, "instance_id": 1,
          "events": [ { "event_id": 1, "event_name": "DoorEvent", "data_type_id": "DoorStatus", "queue_depth": 2,
            "dds_endpoint": { "domain_ids": [1], "topic_name": "vehicle/door_status" } } ] }
      ],
      "ddsToMwcomRoutes": [
        { "instance_specifier": "app_b/DoorStatus", "service_id": 200, "instance_id": 2,
          "events": [ { "event_id": 1, "event_name": "DoorEvent", "data_type_id": "DoorStatus", "queue_depth": 3,
            "dds_endpoint": { "domain_ids": [2], "topic_name": "remote/door_status" } } ] }
      ]
    })";

    score::json::JsonParser json_parser;
    auto parse_res = json_parser.FromBuffer(json_content);
    ASSERT_TRUE(parse_res.has_value());
    auto root = std::move(parse_res).value();

    ConfigParser parser;
    auto result = parser.Parse(root);
    ASSERT_TRUE(result.has_value());

    const auto& parsed = result.value();
    const auto& cfg = parsed.config;
    const auto& cap = parsed.capacity;

    EXPECT_EQ(cfg.data_types[0].default_representation, dds::DataRepresentation::kXcdr2);
    EXPECT_EQ(cfg.unique_domain_ids.size(), 2U);
    EXPECT_EQ(cfg.unique_domain_ids.count(1), 1U);
    EXPECT_EQ(cfg.unique_domain_ids.count(2), 1U);

    ASSERT_EQ(cfg.local_services.size(), 1U);
    ASSERT_EQ(cfg.remote_services.size(), 1U);

    EXPECT_EQ(cfg.remote_services[0].key.service_id, 200U);
    EXPECT_EQ(cfg.remote_services[0].key.instance_id, 2U);
    EXPECT_EQ(cfg.remote_services[0].expected_provider_id, 20002U);

    ASSERT_EQ(cfg.local_services.size(), 1U);
    ASSERT_EQ(cfg.remote_services.size(), 1U);
    EXPECT_EQ(cfg.remote_services[0].key.service_id, 200U);
    EXPECT_EQ(cfg.remote_services[0].key.instance_id, 2U);

    EXPECT_EQ(cap.local_services, 1U);
    EXPECT_EQ(cap.remote_services, 1U);
    EXPECT_EQ(cap.local_events, 1U);
    EXPECT_EQ(cap.remote_events, 1U);
    EXPECT_EQ(cap.mwcom_to_dds_routes, 1U);
    EXPECT_EQ(cap.dds_to_mwcom_routes, 1U);
    EXPECT_EQ(cap.dds_domains, 2U);
    EXPECT_EQ(cap.route_references, 2U);
    EXPECT_EQ(cap.outgoing_sd_connectors, 1U);
    EXPECT_EQ(cap.incoming_sd_connectors, 1U);
}

TEST(ConfigParserTest, RejectMissingProviderId) {
    const std::string json_content = R"({
      "ipc": { "channel_name": "dds_gateway_ipc" },
      "dataTypes": [],
      "mwcomToDdsRoutes": []
    })";

    score::json::JsonParser json_parser;
    auto parse_res = json_parser.FromBuffer(json_content);
    ASSERT_TRUE(parse_res.has_value());
    auto root = std::move(parse_res).value();

    ConfigParser parser;
    auto result = parser.Parse(root);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ::dds::DdsGwError::MissingRequiredField);
}

TEST(ConfigParserTest, RejectInvalidRepresentation) {
    const std::string json_content = R"({
      "provider_id": 20001,
      "ipc": { "channel_name": "dds_gateway_ipc" },
      "dataTypes": [
        { "id": "TypeA", "dds_type_name": "TypeA", "default_representation": "UNKNOWN_REP",
          "typeDefinition": [ { "name": "field", "kind": "uint8" } ] }
      ]
    })";

    score::json::JsonParser json_parser;
    auto parse_res = json_parser.FromBuffer(json_content);
    ASSERT_TRUE(parse_res.has_value());
    auto root = std::move(parse_res).value();

    ConfigParser parser;
    auto result = parser.Parse(root);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ::dds::DdsGwError::InvalidConfigurationValue);
}

TEST(ConfigParserTest, RejectDuplicateTypeIds) {
    const std::string json_content = R"({
      "provider_id": 20001,
      "ipc": { "channel_name": "dds_gateway_ipc" },
      "dataTypes": [
        { "id": "TypeA", "dds_type_name": "TypeA1", "default_representation": "XCDR1",
          "typeDefinition": [ { "name": "field", "kind": "uint8" } ] },
        { "id": "TypeA", "dds_type_name": "TypeA2", "default_representation": "XCDR1",
          "typeDefinition": [ { "name": "field", "kind": "uint8" } ] }
      ]
    })";

    score::json::JsonParser json_parser;
    auto parse_res = json_parser.FromBuffer(json_content);
    ASSERT_TRUE(parse_res.has_value());
    auto root = std::move(parse_res).value();

    ConfigParser parser;
    auto result = parser.Parse(root);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ::dds::DdsGwError::DuplicateConfigurationEntry);
}

TEST(ConfigParserTest, RejectRouteWithUnknownDataTypeId) {
    const std::string json_content = R"({
      "provider_id": 20001,
      "ipc": { "channel_name": "dds_gateway_ipc" },
      "dataTypes": [
        { "id": "TypeA", "dds_type_name": "TypeA", "default_representation": "XCDR1",
          "typeDefinition": [ { "name": "field", "kind": "uint8" } ] }
      ],
      "mwcomToDdsRoutes": [
        { "instance_specifier": "app/A", "service_id": 1, "instance_id": 1,
          "events": [ { "event_id": 1, "event_name": "Ev1", "data_type_id": "UnknownType",
            "dds_endpoint": { "domain_ids": [0], "topic_name": "topic1" } } ] }
      ]
    })";

    score::json::JsonParser json_parser;
    auto parse_res = json_parser.FromBuffer(json_content);
    ASSERT_TRUE(parse_res.has_value());
    auto root = std::move(parse_res).value();

    ConfigParser parser;
    auto result = parser.Parse(root);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ::dds::DdsGwError::InvalidConfigurationValue);
}

TEST(ConfigParserTest, RejectFlatRouteMissingEvents) {
    const std::string json_content = R"({
      "provider_id": 20001,
      "ipc": { "channel_name": "dds_gateway_ipc" },
      "dataTypes": [
        { "id": "SpeedType", "dds_type_name": "Vehicle::Speed", "default_representation": "XCDR1",
          "typeDefinition": [ { "name": "field", "kind": "uint8" } ] }
      ],
      "mwcomToDdsRoutes": [
        {
          "instance_specifier": "car/Speed",
          "service_id": 300,
          "instance_id": 1,
          "event_id": 10,
          "data_type_id": "SpeedType",
          "dds_endpoint": { "domain_ids": [0], "topic_name": "speed_topic" }
        }
      ]
    })";

    score::json::JsonParser json_parser;
    auto parse_res = json_parser.FromBuffer(json_content);
    ASSERT_TRUE(parse_res.has_value());
    auto root = std::move(parse_res).value();

    ConfigParser parser;
    auto result = parser.Parse(root);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ::dds::DdsGwError::MissingRequiredField);
    EXPECT_EQ(result.error().UserMessage(), "Route entry missing required 'events' list");
}

TEST(ConfigParserTest, RejectRouteWithEmptyEvents) {
    const std::string json_content = R"({
      "provider_id": 20001,
      "ipc": { "channel_name": "dds_gateway_ipc" },
      "dataTypes": [
        { "id": "SpeedType", "dds_type_name": "Vehicle::Speed", "default_representation": "XCDR1",
          "typeDefinition": [ { "name": "field", "kind": "uint8" } ] }
      ],
      "mwcomToDdsRoutes": [
        {
          "instance_specifier": "car/Speed",
          "service_id": 300,
          "instance_id": 1,
          "events": []
        }
      ]
    })";

    score::json::JsonParser json_parser;
    auto parse_res = json_parser.FromBuffer(json_content);
    ASSERT_TRUE(parse_res.has_value());
    auto root = std::move(parse_res).value();

    ConfigParser parser;
    auto result = parser.Parse(root);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ::dds::DdsGwError::InvalidConfigurationValue);
    EXPECT_EQ(result.error().UserMessage(), "'events' list cannot be empty; at least one event is required");
}

TEST(ConfigParserTest, RejectRouteWithNonListEvents) {
    const std::string json_content = R"({
      "provider_id": 20001,
      "ipc": { "channel_name": "dds_gateway_ipc" },
      "dataTypes": [
        { "id": "SpeedType", "dds_type_name": "Vehicle::Speed", "default_representation": "XCDR1",
          "typeDefinition": [ { "name": "field", "kind": "uint8" } ] }
      ],
      "mwcomToDdsRoutes": [
        {
          "instance_specifier": "car/Speed",
          "service_id": 300,
          "instance_id": 1,
          "events": "not_a_list"
        }
      ]
    })";

    score::json::JsonParser json_parser;
    auto parse_res = json_parser.FromBuffer(json_content);
    ASSERT_TRUE(parse_res.has_value());
    auto root = std::move(parse_res).value();

    ConfigParser parser;
    auto result = parser.Parse(root);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ::dds::DdsGwError::InvalidConfigurationFormat);
    EXPECT_EQ(result.error().UserMessage(), "'events' field must be a JSON list");
}

TEST(ConfigParserTest, MultiEventServiceAndRouteIndices) {
    const std::string json_content = R"({
      "provider_id": 20001,
      "ipc": { "channel_name": "dds_gateway_ipc" },
      "dataTypes": [
        { "id": "TypeA", "dds_type_name": "TypeA", "default_representation": "XCDR1",
          "typeDefinition": [ { "name": "field", "kind": "uint8" } ] }
      ],
      "mwcomToDdsRoutes": [
        {
          "instance_specifier": "app/Service1",
          "service_id": 100,
          "instance_id": 1,
          "events": [
            { "event_id": 1, "event_name": "Ev1", "data_type_id": "TypeA", "queue_depth": 1,
              "dds_endpoint": { "domain_ids": [0], "topic_name": "topic1" } },
            { "event_id": 2, "event_name": "Ev2", "data_type_id": "TypeA", "queue_depth": 2,
              "dds_endpoint": { "domain_ids": [0], "topic_name": "topic2" } }
          ]
        }
      ]
    })";

    score::json::JsonParser json_parser;
    auto parse_res = json_parser.FromBuffer(json_content);
    ASSERT_TRUE(parse_res.has_value());
    auto root = std::move(parse_res).value();

    ConfigParser parser;
    auto result = parser.Parse(root);
    ASSERT_TRUE(result.has_value());

    const auto& parsed = result.value();
    EXPECT_EQ(parsed.capacity.local_services, 1U);
    EXPECT_EQ(parsed.capacity.local_events, 2U);
    EXPECT_EQ(parsed.capacity.mwcom_to_dds_routes, 2U);
    EXPECT_EQ(parsed.capacity.route_references, 2U);

    const auto& s_grp = parsed.config.local_services[0];
    ASSERT_EQ(s_grp.events.size(), 2U);
    EXPECT_EQ(s_grp.events[0].event_id, 1U);
    EXPECT_EQ(s_grp.events[0].route_indices, std::vector<service::RouteIndex>{0U});
    EXPECT_EQ(s_grp.events[1].event_id, 2U);
    EXPECT_EQ(s_grp.events[1].route_indices, std::vector<service::RouteIndex>{1U});
}

TEST(ConfigParserTest, RejectZeroQueueDepth) {
    const std::string json_content = R"({
      "provider_id": 20001,
      "ipc": { "channel_name": "dds_gateway_ipc" },
      "dataTypes": [
        { "id": "TypeA", "dds_type_name": "TypeA", "default_representation": "XCDR1",
          "typeDefinition": [ { "name": "field", "kind": "uint8" } ] }
      ],
      "mwcomToDdsRoutes": [
        { "instance_specifier": "app/A", "service_id": 1, "instance_id": 1,
          "events": [ { "event_id": 1, "event_name": "Ev1", "data_type_id": "TypeA", "queue_depth": 0,
            "dds_endpoint": { "domain_ids": [0], "topic_name": "topic1" } } ] }
      ]
    })";

    score::json::JsonParser json_parser;
    auto parse_res = json_parser.FromBuffer(json_content);
    ASSERT_TRUE(parse_res.has_value());
    auto root = std::move(parse_res).value();

    ConfigParser parser;
    auto result = parser.Parse(root);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ::dds::DdsGwError::InvalidConfigurationValue);
    EXPECT_EQ(result.error().UserMessage(), "Event entry 'queue_depth' cannot be zero");
}

TEST(ConfigParserTest, ParseConfigWithoutLimitsFieldSuccess) {
    const std::string json_content = R"({
      "provider_id": 20001,
      "ipc": { "channel_name": "dds_gateway_ipc" },
      "dataTypes": [
        { "id": "TypeA", "dds_type_name": "TypeA", "default_representation": "XCDR1",
          "typeDefinition": [ { "name": "field", "kind": "uint8" } ] },
        { "id": "TypeB", "dds_type_name": "TypeB", "default_representation": "XCDR1",
          "typeDefinition": [ { "name": "field", "kind": "uint8" } ] }
      ],
      "mwcomToDdsRoutes": [
        { "instance_specifier": "app/A", "service_id": 1, "instance_id": 1,
          "events": [
            { "event_id": 1, "event_name": "Ev1", "data_type_id": "TypeA", "queue_depth": 1,
              "dds_endpoint": { "domain_ids": [0], "topic_name": "topic1" } },
            { "event_id": 2, "event_name": "Ev2", "data_type_id": "TypeB", "queue_depth": 1,
              "dds_endpoint": { "domain_ids": [0], "topic_name": "topic2" } }
          ]
        }
      ]
    })";

    score::json::JsonParser json_parser;
    auto parse_res = json_parser.FromBuffer(json_content);
    ASSERT_TRUE(parse_res.has_value());
    auto root = std::move(parse_res).value();

    ConfigParser parser;
    auto result = parser.Parse(root);
    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(result.value().config.data_types.size(), 2U);
    EXPECT_EQ(result.value().config.mwcom_to_dds_routes.size(), 2U);
}

TEST(ConfigParserTest, IgnoreLegacyLimitsFieldSuccess) {
    const std::string json_content = R"({
      "limits": { "max_types": 1, "max_routes": 1 },
      "provider_id": 20001,
      "ipc": { "channel_name": "dds_gateway_ipc" },
      "dataTypes": [
        { "id": "TypeA", "dds_type_name": "TypeA", "default_representation": "XCDR1",
          "typeDefinition": [ { "name": "field", "kind": "uint8" } ] },
        { "id": "TypeB", "dds_type_name": "TypeB", "default_representation": "XCDR1",
          "typeDefinition": [ { "name": "field", "kind": "uint8" } ] }
      ],
      "mwcomToDdsRoutes": [
        { "instance_specifier": "app/A", "service_id": 1, "instance_id": 1,
          "events": [
            { "event_id": 1, "event_name": "Ev1", "data_type_id": "TypeA", "queue_depth": 1,
              "dds_endpoint": { "domain_ids": [0], "topic_name": "topic1" } },
            { "event_id": 2, "event_name": "Ev2", "data_type_id": "TypeB", "queue_depth": 1,
              "dds_endpoint": { "domain_ids": [0], "topic_name": "topic2" } }
          ]
        }
      ]
    })";

    score::json::JsonParser json_parser;
    auto parse_res = json_parser.FromBuffer(json_content);
    ASSERT_TRUE(parse_res.has_value());
    auto root = std::move(parse_res).value();

    ConfigParser parser;
    auto result = parser.Parse(root);
    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(result.value().config.data_types.size(), 2U);
    EXPECT_EQ(result.value().config.mwcom_to_dds_routes.size(), 2U);
}

TEST(ConfigParserTest, RejectScalarDomainId) {
    const std::string json_content = R"({
      "provider_id": 20001,
      "ipc": { "channel_name": "dds_gateway_ipc" },
      "dataTypes": [
        { "id": "TypeA", "dds_type_name": "TypeA", "default_representation": "XCDR1",
          "typeDefinition": [ { "name": "field", "kind": "uint8" } ] }
      ],
      "mwcomToDdsRoutes": [
        { "instance_specifier": "app/A", "service_id": 1, "instance_id": 1,
          "events": [ { "event_id": 1, "event_name": "Ev1", "data_type_id": "TypeA", "queue_depth": 1,
            "dds_endpoint": { "domain_ids": 0, "topic_name": "topic1" } } ] }
      ]
    })";

    score::json::JsonParser json_parser;
    auto parse_res = json_parser.FromBuffer(json_content);
    ASSERT_TRUE(parse_res.has_value());
    auto root = std::move(parse_res).value();

    ConfigParser parser;
    auto result = parser.Parse(root);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ::dds::DdsGwError::InvalidConfigurationFormat);
    EXPECT_EQ(result.error().UserMessage(), "'domain_ids' must be a JSON list");
}

TEST(ConfigParserTest, RejectEmptyDomainIdList) {
    const std::string json_content = R"({
      "provider_id": 20001,
      "ipc": { "channel_name": "dds_gateway_ipc" },
      "dataTypes": [
        { "id": "TypeA", "dds_type_name": "TypeA", "default_representation": "XCDR1",
          "typeDefinition": [ { "name": "field", "kind": "uint8" } ] }
      ],
      "mwcomToDdsRoutes": [
        { "instance_specifier": "app/A", "service_id": 1, "instance_id": 1,
          "events": [ { "event_id": 1, "event_name": "Ev1", "data_type_id": "TypeA", "queue_depth": 1,
            "dds_endpoint": { "domain_ids": [], "topic_name": "topic1" } } ] }
      ]
    })";

    score::json::JsonParser json_parser;
    auto parse_res = json_parser.FromBuffer(json_content);
    ASSERT_TRUE(parse_res.has_value());
    auto root = std::move(parse_res).value();

    ConfigParser parser;
    auto result = parser.Parse(root);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ::dds::DdsGwError::InvalidConfigurationValue);
    EXPECT_EQ(result.error().UserMessage(), "'domain_ids' list cannot be empty; at least one domain ID is required");
}

TEST(ConfigParserTest, RejectDuplicateDomainIds) {
    const std::string json_content = R"({
      "provider_id": 20001,
      "ipc": { "channel_name": "dds_gateway_ipc" },
      "dataTypes": [
        { "id": "TypeA", "dds_type_name": "TypeA", "default_representation": "XCDR1",
          "typeDefinition": [ { "name": "field", "kind": "uint8" } ] }
      ],
      "mwcomToDdsRoutes": [
        { "instance_specifier": "app/A", "service_id": 1, "instance_id": 1,
          "events": [ { "event_id": 1, "event_name": "Ev1", "data_type_id": "TypeA", "queue_depth": 1,
            "dds_endpoint": { "domain_ids": [1, 2, 2], "topic_name": "topic1" } } ] }
      ]
    })";

    score::json::JsonParser json_parser;
    auto parse_res = json_parser.FromBuffer(json_content);
    ASSERT_TRUE(parse_res.has_value());
    auto root = std::move(parse_res).value();

    ConfigParser parser;
    auto result = parser.Parse(root);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ::dds::DdsGwError::DuplicateConfigurationEntry);
    EXPECT_EQ(result.error().UserMessage(), "Duplicate domain ID found in domain_ids list");
}

TEST(ConfigParserTest, RejectNonIntegerDomainId) {
    const std::string json_content = R"({
      "provider_id": 20001,
      "ipc": { "channel_name": "dds_gateway_ipc" },
      "dataTypes": [
        { "id": "TypeA", "dds_type_name": "TypeA", "default_representation": "XCDR1",
          "typeDefinition": [ { "name": "field", "kind": "uint8" } ] }
      ],
      "mwcomToDdsRoutes": [
        { "instance_specifier": "app/A", "service_id": 1, "instance_id": 1,
          "events": [ { "event_id": 1, "event_name": "Ev1", "data_type_id": "TypeA", "queue_depth": 1,
            "dds_endpoint": { "domain_ids": ["not_a_number"], "topic_name": "topic1" } } ] }
      ]
    })";

    score::json::JsonParser json_parser;
    auto parse_res = json_parser.FromBuffer(json_content);
    ASSERT_TRUE(parse_res.has_value());
    auto root = std::move(parse_res).value();

    ConfigParser parser;
    auto result = parser.Parse(root);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ::dds::DdsGwError::InvalidConfigurationValue);
    EXPECT_EQ(result.error().UserMessage(), "Domain ID in list must be a valid non-negative 32-bit integer");
}

TEST(ConfigParserTest, AcceptMultipleUniqueDomainIds) {
    const std::string json_content = R"({
      "provider_id": 20001,
      "ipc": { "channel_name": "dds_gateway_ipc" },
      "dataTypes": [
        { "id": "TypeA", "dds_type_name": "TypeA", "default_representation": "XCDR1",
          "typeDefinition": [ { "name": "field", "kind": "uint8" } ] }
      ],
      "mwcomToDdsRoutes": [
        { "instance_specifier": "app/A", "service_id": 1, "instance_id": 1,
          "events": [ { "event_id": 1, "event_name": "Ev1", "data_type_id": "TypeA", "queue_depth": 1,
            "dds_endpoint": { "domain_ids": [1, 2, 3], "topic_name": "topic1" } } ] }
      ]
    })";

    score::json::JsonParser json_parser;
    auto parse_res = json_parser.FromBuffer(json_content);
    ASSERT_TRUE(parse_res.has_value());
    auto root = std::move(parse_res).value();

    ConfigParser parser;
    auto result = parser.Parse(root);
    ASSERT_TRUE(result.has_value());

    const auto& cfg = result.value().config;
    ASSERT_EQ(cfg.mwcom_to_dds_routes[0].dds_dest->domain_ids.size(), 3U);
    EXPECT_EQ(cfg.mwcom_to_dds_routes[0].dds_dest->domain_ids[0], 1U);
    EXPECT_EQ(cfg.mwcom_to_dds_routes[0].dds_dest->domain_ids[1], 2U);
    EXPECT_EQ(cfg.mwcom_to_dds_routes[0].dds_dest->domain_ids[2], 3U);

    EXPECT_EQ(cfg.unique_domain_ids.size(), 3U);
    EXPECT_EQ(cfg.unique_domain_ids.count(1U), 1U);
    EXPECT_EQ(cfg.unique_domain_ids.count(2U), 1U);
    EXPECT_EQ(cfg.unique_domain_ids.count(3U), 1U);
}

TEST(ConfigParserTest, RejectNonObjectRoot) {
    const std::string json_content = R"([])";

    score::json::JsonParser json_parser;
    auto parse_res = json_parser.FromBuffer(json_content);
    ASSERT_TRUE(parse_res.has_value());
    auto root = std::move(parse_res).value();

    ConfigParser parser;
    auto result = parser.Parse(root);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ::dds::DdsGwError::InvalidConfigurationFormat);
    EXPECT_EQ(result.error().Message(), "Invalid configuration format");
    EXPECT_FALSE(result.error().UserMessage().empty());
}

TEST(ConfigParserTest, ErrorProvidesHelpfulUserMessage) {
    const std::string json_content = R"({
      "provider_id": 20001,
      "ipc": { "channel_name": "" }
    })";

    score::json::JsonParser json_parser;
    auto parse_res = json_parser.FromBuffer(json_content);
    ASSERT_TRUE(parse_res.has_value());
    auto root = std::move(parse_res).value();

    ConfigParser parser;
    auto result = parser.Parse(root);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ::dds::DdsGwError::InvalidConfigurationValue);
    EXPECT_EQ(result.error().Message(), "Invalid configuration value");
    EXPECT_EQ(result.error().UserMessage(), "'ipc.channel_name' cannot be empty");
}

TEST(ConfigParserTest, RejectMissingTopicName) {
    const std::string json_content = R"({
      "provider_id": 20001,
      "ipc": { "channel_name": "dds_gateway_ipc" },
      "dataTypes": [
        { "id": "TypeA", "dds_type_name": "TypeA", "default_representation": "XCDR1",
          "typeDefinition": [ { "name": "field", "kind": "uint8" } ] }
      ],
      "mwcomToDdsRoutes": [
        { "instance_specifier": "app/A", "service_id": 1, "instance_id": 1,
          "events": [ { "event_id": 1, "event_name": "Ev1", "data_type_id": "TypeA", "queue_depth": 1,
            "dds_endpoint": { "domain_ids": [0] } } ] }
      ]
    })";

    score::json::JsonParser json_parser;
    auto parse_res = json_parser.FromBuffer(json_content);
    ASSERT_TRUE(parse_res.has_value());
    auto root = std::move(parse_res).value();

    ConfigParser parser;
    auto result = parser.Parse(root);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ::dds::DdsGwError::MissingRequiredField);
    EXPECT_EQ(result.error().UserMessage(), "Endpoint missing required 'topic_name'");
}

TEST(ConfigParserTest, RejectEmptyTopicName) {
    const std::string json_content = R"({
      "provider_id": 20001,
      "ipc": { "channel_name": "dds_gateway_ipc" },
      "dataTypes": [
        { "id": "TypeA", "dds_type_name": "TypeA", "default_representation": "XCDR1",
          "typeDefinition": [ { "name": "field", "kind": "uint8" } ] }
      ],
      "mwcomToDdsRoutes": [
        { "instance_specifier": "app/A", "service_id": 1, "instance_id": 1,
          "events": [ { "event_id": 1, "event_name": "Ev1", "data_type_id": "TypeA", "queue_depth": 1,
            "dds_endpoint": { "domain_ids": [0], "topic_name": "" } } ] }
      ]
    })";

    score::json::JsonParser json_parser;
    auto parse_res = json_parser.FromBuffer(json_content);
    ASSERT_TRUE(parse_res.has_value());
    auto root = std::move(parse_res).value();

    ConfigParser parser;
    auto result = parser.Parse(root);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ::dds::DdsGwError::InvalidConfigurationValue);
    EXPECT_EQ(result.error().UserMessage(), "Endpoint 'topic_name' cannot be empty");
}

TEST(ConfigParserTest, RejectNonStringTopicName) {
    const std::string json_content = R"({
      "provider_id": 20001,
      "ipc": { "channel_name": "dds_gateway_ipc" },
      "dataTypes": [
        { "id": "TypeA", "dds_type_name": "TypeA", "default_representation": "XCDR1",
          "typeDefinition": [ { "name": "field", "kind": "uint8" } ] }
      ],
      "mwcomToDdsRoutes": [
        { "instance_specifier": "app/A", "service_id": 1, "instance_id": 1,
          "events": [ { "event_id": 1, "event_name": "Ev1", "data_type_id": "TypeA", "queue_depth": 1,
            "dds_endpoint": { "domain_ids": [0], "topic_name": 12345 } } ] }
      ]
    })";

    score::json::JsonParser json_parser;
    auto parse_res = json_parser.FromBuffer(json_content);
    ASSERT_TRUE(parse_res.has_value());
    auto root = std::move(parse_res).value();

    ConfigParser parser;
    auto result = parser.Parse(root);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ::dds::DdsGwError::InvalidConfigurationFormat);
    EXPECT_EQ(result.error().UserMessage(), "Endpoint 'topic_name' must be a string");
}

TEST(ConfigParserTest, BuildServiceGroupsRejectConflictingInstanceSpecifier) {
    const std::string json_content = R"({
      "provider_id": 20001,
      "ipc": { "channel_name": "dds_gateway_ipc" },
      "dataTypes": [
        { "id": "TypeA", "dds_type_name": "TypeA", "default_representation": "XCDR1",
          "typeDefinition": [ { "name": "field", "kind": "uint8" } ] }
      ],
      "mwcomToDdsRoutes": [
        { "instance_specifier": "app/SpecA", "service_id": 100, "instance_id": 1,
          "events": [ { "event_id": 1, "event_name": "Ev1", "data_type_id": "TypeA", "queue_depth": 1,
            "dds_endpoint": { "domain_ids": [0], "topic_name": "topic1" } } ] },
        { "instance_specifier": "app/SpecB", "service_id": 100, "instance_id": 1,
          "events": [ { "event_id": 2, "event_name": "Ev2", "data_type_id": "TypeA", "queue_depth": 1,
            "dds_endpoint": { "domain_ids": [0], "topic_name": "topic2" } } ] }
      ]
    })";

    score::json::JsonParser json_parser;
    auto parse_res = json_parser.FromBuffer(json_content);
    ASSERT_TRUE(parse_res.has_value());
    auto root = std::move(parse_res).value();

    ConfigParser parser;
    auto result = parser.Parse(root);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ::dds::DdsGwError::BadParameter);
}

TEST(ConfigParserTest, BuildServiceGroupsRejectConflictingEventName) {
    const std::string json_content = R"({
      "provider_id": 20001,
      "ipc": { "channel_name": "dds_gateway_ipc" },
      "dataTypes": [
        { "id": "TypeA", "dds_type_name": "TypeA", "default_representation": "XCDR1",
          "typeDefinition": [ { "name": "field", "kind": "uint8" } ] }
      ],
      "mwcomToDdsRoutes": [
        { "instance_specifier": "app/SpecA", "service_id": 100, "instance_id": 1,
          "events": [
            { "event_id": 1, "event_name": "Ev1", "data_type_id": "TypeA", "queue_depth": 1,
              "dds_endpoint": { "domain_ids": [0], "topic_name": "topic1" } },
            { "event_id": 1, "event_name": "EvDifferent", "data_type_id": "TypeA", "queue_depth": 1,
              "dds_endpoint": { "domain_ids": [1], "topic_name": "topic2" } }
          ] }
      ]
    })";

    score::json::JsonParser json_parser;
    auto parse_res = json_parser.FromBuffer(json_content);
    ASSERT_TRUE(parse_res.has_value());
    auto root = std::move(parse_res).value();

    ConfigParser parser;
    auto result = parser.Parse(root);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ::dds::DdsGwError::BadParameter);
}

TEST(ConfigParserTest, BuildServiceGroupsRejectConflictingDataTypeId) {
    const std::string json_content = R"({
      "provider_id": 20001,
      "ipc": { "channel_name": "dds_gateway_ipc" },
      "dataTypes": [
        { "id": "TypeA", "dds_type_name": "TypeA", "default_representation": "XCDR1",
          "typeDefinition": [ { "name": "field", "kind": "uint8" } ] },
        { "id": "TypeB", "dds_type_name": "TypeB", "default_representation": "XCDR1",
          "typeDefinition": [ { "name": "field", "kind": "uint8" } ] }
      ],
      "mwcomToDdsRoutes": [
        { "instance_specifier": "app/SpecA", "service_id": 100, "instance_id": 1,
          "events": [
            { "event_id": 1, "event_name": "Ev1", "data_type_id": "TypeA", "queue_depth": 1,
              "dds_endpoint": { "domain_ids": [0], "topic_name": "topic1" } },
            { "event_id": 1, "event_name": "Ev1", "data_type_id": "TypeB", "queue_depth": 1,
              "dds_endpoint": { "domain_ids": [1], "topic_name": "topic2" } }
          ] }
      ]
    })";

    score::json::JsonParser json_parser;
    auto parse_res = json_parser.FromBuffer(json_content);
    ASSERT_TRUE(parse_res.has_value());
    auto root = std::move(parse_res).value();

    ConfigParser parser;
    auto result = parser.Parse(root);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ::dds::DdsGwError::BadParameter);
}

TEST(ConfigParserTest, BuildServiceGroupsRejectConflictingQueueDepth) {
    const std::string json_content = R"({
      "provider_id": 20001,
      "ipc": { "channel_name": "dds_gateway_ipc" },
      "dataTypes": [
        { "id": "TypeA", "dds_type_name": "TypeA", "default_representation": "XCDR1",
          "typeDefinition": [ { "name": "field", "kind": "uint8" } ] }
      ],
      "mwcomToDdsRoutes": [
        { "instance_specifier": "app/SpecA", "service_id": 100, "instance_id": 1,
          "events": [
            { "event_id": 1, "event_name": "Ev1", "data_type_id": "TypeA", "queue_depth": 2,
              "dds_endpoint": { "domain_ids": [0], "topic_name": "topic1" } },
            { "event_id": 1, "event_name": "Ev1", "data_type_id": "TypeA", "queue_depth": 5,
              "dds_endpoint": { "domain_ids": [1], "topic_name": "topic2" } }
          ] }
      ]
    })";

    score::json::JsonParser json_parser;
    auto parse_res = json_parser.FromBuffer(json_content);
    ASSERT_TRUE(parse_res.has_value());
    auto root = std::move(parse_res).value();

    ConfigParser parser;
    auto result = parser.Parse(root);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ::dds::DdsGwError::BadParameter);
}

TEST(ConfigParserTest, BuildServiceGroupsRemoteRejectConflictingInstanceSpecifier) {
    const std::string json_content = R"({
      "provider_id": 20001,
      "ipc": { "channel_name": "dds_gateway_ipc" },
      "dataTypes": [
        { "id": "TypeA", "dds_type_name": "TypeA", "default_representation": "XCDR1",
          "typeDefinition": [ { "name": "field", "kind": "uint8" } ] }
      ],
      "ddsToMwcomRoutes": [
        { "instance_specifier": "remote/SpecA", "service_id": 200, "instance_id": 1,
          "events": [ { "event_id": 1, "event_name": "Ev1", "data_type_id": "TypeA", "queue_depth": 1,
            "dds_endpoint": { "domain_ids": [0], "topic_name": "topic1" } } ] },
        { "instance_specifier": "remote/SpecB", "service_id": 200, "instance_id": 1,
          "events": [ { "event_id": 2, "event_name": "Ev2", "data_type_id": "TypeA", "queue_depth": 1,
            "dds_endpoint": { "domain_ids": [0], "topic_name": "topic2" } } ] }
      ]
    })";

    score::json::JsonParser json_parser;
    auto parse_res = json_parser.FromBuffer(json_content);
    ASSERT_TRUE(parse_res.has_value());
    auto root = std::move(parse_res).value();

    ConfigParser parser;
    auto result = parser.Parse(root);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ::dds::DdsGwError::BadParameter);
}

TEST(ConfigParserTest, BuildServiceGroupsMultiRouteSameEventSuccess) {
    const std::string json_content = R"({
      "provider_id": 20001,
      "ipc": { "channel_name": "dds_gateway_ipc" },
      "dataTypes": [
        { "id": "TypeA", "dds_type_name": "TypeA", "default_representation": "XCDR1",
          "typeDefinition": [ { "name": "field", "kind": "uint8" } ] }
      ],
      "mwcomToDdsRoutes": [
        { "instance_specifier": "app/SpecA", "service_id": 100, "instance_id": 1,
          "events": [
            { "event_id": 1, "event_name": "Ev1", "data_type_id": "TypeA", "queue_depth": 2,
              "dds_endpoint": { "domain_ids": [0], "topic_name": "topic1" } },
            { "event_id": 1, "event_name": "Ev1", "data_type_id": "TypeA", "queue_depth": 2,
              "dds_endpoint": { "domain_ids": [1], "topic_name": "topic2" } }
          ] }
      ]
    })";

    score::json::JsonParser json_parser;
    auto parse_res = json_parser.FromBuffer(json_content);
    ASSERT_TRUE(parse_res.has_value());
    auto root = std::move(parse_res).value();

    ConfigParser parser;
    auto result = parser.Parse(root);
    ASSERT_TRUE(result.has_value());

    const auto& config = result.value().config;
    ASSERT_EQ(config.local_services.size(), 1U);
    ASSERT_EQ(config.local_services[0].events.size(), 1U);
    EXPECT_EQ(config.local_services[0].events[0].event_id, 1U);
    EXPECT_EQ(config.local_services[0].events[0].queue_depth, 2U);
    ASSERT_EQ(config.local_services[0].events[0].route_indices.size(), 2U);
    EXPECT_EQ(config.local_services[0].events[0].route_indices[0], 0U);
    EXPECT_EQ(config.local_services[0].events[0].route_indices[1], 1U);
    ASSERT_EQ(config.local_services.size(), 1U);
    EXPECT_EQ(config.local_services[0].key.service_id, 100U);
    EXPECT_EQ(config.local_services[0].key.instance_id, 1U);
}

TEST(ConfigParserTest, RemoteServicesGroupUniqueKeys) {
    const std::string json_content = R"({
      "provider_id": 20001,
      "ipc": { "channel_name": "dds_gateway_ipc" },
      "dataTypes": [
        { "id": "TypeA", "dds_type_name": "TypeA", "default_representation": "XCDR1",
          "typeDefinition": [ { "name": "field", "kind": "uint8" } ] }
      ],
      "ddsToMwcomRoutes": [
        { "instance_specifier": "remote/SpecA", "service_id": 200, "instance_id": 1,
          "events": [
            { "event_id": 1, "event_name": "Ev1", "data_type_id": "TypeA", "queue_depth": 1,
              "dds_endpoint": { "domain_ids": [0], "topic_name": "topic1" } },
            { "event_id": 2, "event_name": "Ev2", "data_type_id": "TypeA", "queue_depth": 1,
              "dds_endpoint": { "domain_ids": [0], "topic_name": "topic2" } }
          ] }
      ]
    })";

    score::json::JsonParser json_parser;
    auto parse_res = json_parser.FromBuffer(json_content);
    ASSERT_TRUE(parse_res.has_value());
    auto root = std::move(parse_res).value();

    ConfigParser parser;
    auto result = parser.Parse(root);
    ASSERT_TRUE(result.has_value());

    const auto& config = result.value().config;
    ASSERT_EQ(config.remote_services.size(), 1U);
    EXPECT_EQ(config.remote_services[0].key.service_id, 200U);
    EXPECT_EQ(config.remote_services[0].key.instance_id, 1U);
}

TEST(ConfigParserTest, RejectMissingInstanceSpecifier) {
    const std::string json_content = R"({
      "provider_id": 20001,
      "ipc": { "channel_name": "dds_gateway_ipc" },
      "dataTypes": [
        { "id": "TypeA", "dds_type_name": "TypeA", "default_representation": "XCDR1",
          "typeDefinition": [ { "name": "field", "kind": "uint8" } ] }
      ],
      "mwcomToDdsRoutes": [
        { "service_id": 100, "instance_id": 1,
          "events": [ { "event_id": 1, "event_name": "Ev1", "data_type_id": "TypeA",
            "dds_endpoint": { "domain_ids": [0], "topic_name": "topic1" } } ] }
      ]
    })";

    score::json::JsonParser json_parser;
    auto parse_res = json_parser.FromBuffer(json_content);
    ASSERT_TRUE(parse_res.has_value());
    auto root = std::move(parse_res).value();

    ConfigParser parser;
    auto result = parser.Parse(root);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ::dds::DdsGwError::MissingRequiredField);
    EXPECT_EQ(result.error().UserMessage(), "Route entry missing required 'instance_specifier'");
}

TEST(ConfigParserTest, RejectMissingServiceId) {
    const std::string json_content = R"({
      "provider_id": 20001,
      "ipc": { "channel_name": "dds_gateway_ipc" },
      "dataTypes": [
        { "id": "TypeA", "dds_type_name": "TypeA", "default_representation": "XCDR1",
          "typeDefinition": [ { "name": "field", "kind": "uint8" } ] }
      ],
      "mwcomToDdsRoutes": [
        { "instance_specifier": "app/SpecA", "instance_id": 1,
          "events": [ { "event_id": 1, "event_name": "Ev1", "data_type_id": "TypeA",
            "dds_endpoint": { "domain_ids": [0], "topic_name": "topic1" } } ] }
      ]
    })";

    score::json::JsonParser json_parser;
    auto parse_res = json_parser.FromBuffer(json_content);
    ASSERT_TRUE(parse_res.has_value());
    auto root = std::move(parse_res).value();

    ConfigParser parser;
    auto result = parser.Parse(root);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ::dds::DdsGwError::MissingRequiredField);
    EXPECT_EQ(result.error().UserMessage(), "Route entry missing required 'service_id'");
}

TEST(ConfigParserTest, RejectMissingInstanceId) {
    const std::string json_content = R"({
      "provider_id": 20001,
      "ipc": { "channel_name": "dds_gateway_ipc" },
      "dataTypes": [
        { "id": "TypeA", "dds_type_name": "TypeA", "default_representation": "XCDR1",
          "typeDefinition": [ { "name": "field", "kind": "uint8" } ] }
      ],
      "mwcomToDdsRoutes": [
        { "instance_specifier": "app/SpecA", "service_id": 100,
          "events": [ { "event_id": 1, "event_name": "Ev1", "data_type_id": "TypeA",
            "dds_endpoint": { "domain_ids": [0], "topic_name": "topic1" } } ] }
      ]
    })";

    score::json::JsonParser json_parser;
    auto parse_res = json_parser.FromBuffer(json_content);
    ASSERT_TRUE(parse_res.has_value());
    auto root = std::move(parse_res).value();

    ConfigParser parser;
    auto result = parser.Parse(root);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ::dds::DdsGwError::MissingRequiredField);
    EXPECT_EQ(result.error().UserMessage(), "Route entry missing required 'instance_id'");
}

TEST(ConfigParserTest, RejectMissingEventId) {
    const std::string json_content = R"({
      "provider_id": 20001,
      "ipc": { "channel_name": "dds_gateway_ipc" },
      "dataTypes": [
        { "id": "TypeA", "dds_type_name": "TypeA", "default_representation": "XCDR1",
          "typeDefinition": [ { "name": "field", "kind": "uint8" } ] }
      ],
      "mwcomToDdsRoutes": [
        { "instance_specifier": "app/SpecA", "service_id": 100, "instance_id": 1,
          "events": [ { "event_name": "Ev1", "data_type_id": "TypeA",
            "dds_endpoint": { "domain_ids": [0], "topic_name": "topic1" } } ] }
      ]
    })";

    score::json::JsonParser json_parser;
    auto parse_res = json_parser.FromBuffer(json_content);
    ASSERT_TRUE(parse_res.has_value());
    auto root = std::move(parse_res).value();

    ConfigParser parser;
    auto result = parser.Parse(root);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ::dds::DdsGwError::MissingRequiredField);
    EXPECT_EQ(result.error().UserMessage(), "Event entry missing required 'event_id'");
}

TEST(ConfigParserTest, RejectMissingEventName) {
    const std::string json_content = R"({
      "provider_id": 20001,
      "ipc": { "channel_name": "dds_gateway_ipc" },
      "dataTypes": [
        { "id": "TypeA", "dds_type_name": "TypeA", "default_representation": "XCDR1",
          "typeDefinition": [ { "name": "field", "kind": "uint8" } ] }
      ],
      "mwcomToDdsRoutes": [
        { "instance_specifier": "app/SpecA", "service_id": 100, "instance_id": 1,
          "events": [ { "event_id": 1, "data_type_id": "TypeA",
            "dds_endpoint": { "domain_ids": [0], "topic_name": "topic1" } } ] }
      ]
    })";

    score::json::JsonParser json_parser;
    auto parse_res = json_parser.FromBuffer(json_content);
    ASSERT_TRUE(parse_res.has_value());
    auto root = std::move(parse_res).value();

    ConfigParser parser;
    auto result = parser.Parse(root);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ::dds::DdsGwError::MissingRequiredField);
    EXPECT_EQ(result.error().UserMessage(), "Event entry missing required 'event_name'");
}

TEST(ConfigParserTest, RejectMissingDataTypeIdInEvent) {
    const std::string json_content = R"({
      "provider_id": 20001,
      "ipc": { "channel_name": "dds_gateway_ipc" },
      "dataTypes": [
        { "id": "TypeA", "dds_type_name": "TypeA", "default_representation": "XCDR1",
          "typeDefinition": [ { "name": "field", "kind": "uint8" } ] }
      ],
      "mwcomToDdsRoutes": [
        { "instance_specifier": "app/SpecA", "service_id": 100, "instance_id": 1,
          "events": [ { "event_id": 1, "event_name": "Ev1",
            "dds_endpoint": { "domain_ids": [0], "topic_name": "topic1" } } ] }
      ]
    })";

    score::json::JsonParser json_parser;
    auto parse_res = json_parser.FromBuffer(json_content);
    ASSERT_TRUE(parse_res.has_value());
    auto root = std::move(parse_res).value();

    ConfigParser parser;
    auto result = parser.Parse(root);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ::dds::DdsGwError::MissingRequiredField);
    EXPECT_EQ(result.error().UserMessage(), "Event entry missing required 'data_type_id'");
}

TEST(ConfigParserTest, RejectMissingDdsEndpoint) {
    const std::string json_content = R"({
      "provider_id": 20001,
      "ipc": { "channel_name": "dds_gateway_ipc" },
      "dataTypes": [
        { "id": "TypeA", "dds_type_name": "TypeA", "default_representation": "XCDR1",
          "typeDefinition": [ { "name": "field", "kind": "uint8" } ] }
      ],
      "mwcomToDdsRoutes": [
        { "instance_specifier": "app/SpecA", "service_id": 100, "instance_id": 1,
          "events": [ { "event_id": 1, "event_name": "Ev1", "data_type_id": "TypeA" } ] }
      ]
    })";

    score::json::JsonParser json_parser;
    auto parse_res = json_parser.FromBuffer(json_content);
    ASSERT_TRUE(parse_res.has_value());
    auto root = std::move(parse_res).value();

    ConfigParser parser;
    auto result = parser.Parse(root);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ::dds::DdsGwError::MissingRequiredField);
    EXPECT_EQ(result.error().UserMessage(), "Event entry missing required DDS endpoint");
}

TEST(ConfigParserTest, RejectDuplicateDdsTypeNames) {
    const std::string json_content = R"({
      "provider_id": 20001,
      "ipc": { "channel_name": "dds_gateway_ipc" },
      "dataTypes": [
        { "id": "TypeA", "dds_type_name": "SameType", "default_representation": "XCDR1",
          "typeDefinition": [ { "name": "field", "kind": "uint8" } ] },
        { "id": "TypeB", "dds_type_name": "SameType", "default_representation": "XCDR1",
          "typeDefinition": [ { "name": "field", "kind": "uint8" } ] }
      ],
      "mwcomToDdsRoutes": []
    })";

    score::json::JsonParser json_parser;
    auto parse_res = json_parser.FromBuffer(json_content);
    ASSERT_TRUE(parse_res.has_value());
    auto root = std::move(parse_res).value();

    ConfigParser parser;
    auto result = parser.Parse(root);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ::dds::DdsGwError::DuplicateConfigurationEntry);
    EXPECT_EQ(result.error().UserMessage(), "Duplicate 'dds_type_name' found in 'dataTypes'");
}

// Tests for new review comment requirements

TEST(ConfigParserTest, RejectMissingDataTypes) {
    const std::string json_content = R"({
      "provider_id": 20001,
      "ipc": { "channel_name": "dds_gateway_ipc" },
      "mwcomToDdsRoutes": []
    })";

    score::json::JsonParser json_parser;
    auto parse_res = json_parser.FromBuffer(json_content);
    ASSERT_TRUE(parse_res.has_value());
    auto root = std::move(parse_res).value();

    ConfigParser parser;
    auto result = parser.Parse(root);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ::dds::DdsGwError::MissingRequiredField);
    EXPECT_EQ(result.error().UserMessage(), "Configuration missing required 'dataTypes' section");
}

TEST(ConfigParserTest, RejectNonListTypeDefinition) {
    const std::string json_content = R"({
      "provider_id": 20001,
      "ipc": { "channel_name": "dds_gateway_ipc" },
      "dataTypes": [
        { "id": "TypeA", "dds_type_name": "TypeA", "default_representation": "XCDR1",
          "typeDefinition": "not_a_list" }
      ],
      "mwcomToDdsRoutes": []
    })";

    score::json::JsonParser json_parser;
    auto parse_res = json_parser.FromBuffer(json_content);
    ASSERT_TRUE(parse_res.has_value());
    auto root = std::move(parse_res).value();

    ConfigParser parser;
    auto result = parser.Parse(root);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ::dds::DdsGwError::InvalidConfigurationFormat);
    EXPECT_EQ(result.error().UserMessage(), "'typeDefinition' must be a JSON list");
}

TEST(ConfigParserTest, RejectEmptyTypeDefinition) {
    const std::string json_content = R"({
      "provider_id": 20001,
      "ipc": { "channel_name": "dds_gateway_ipc" },
      "dataTypes": [
        { "id": "TypeA", "dds_type_name": "TypeA", "default_representation": "XCDR1",
          "typeDefinition": [] }
      ],
      "mwcomToDdsRoutes": []
    })";

    score::json::JsonParser json_parser;
    auto parse_res = json_parser.FromBuffer(json_content);
    ASSERT_TRUE(parse_res.has_value());
    auto root = std::move(parse_res).value();

    ConfigParser parser;
    auto result = parser.Parse(root);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ::dds::DdsGwError::InvalidConfigurationValue);
    EXPECT_EQ(result.error().UserMessage(), "'typeDefinition' must not be empty");
}

TEST(ConfigParserTest, RejectNonExactRepresentation) {
    const std::string json_content = R"({
      "provider_id": 20001,
      "ipc": { "channel_name": "dds_gateway_ipc" },
      "dataTypes": [
        { "id": "TypeA", "dds_type_name": "TypeA", "default_representation": "xcdr1",
          "typeDefinition": [ { "name": "f", "kind": "uint8" } ] }
      ],
      "mwcomToDdsRoutes": []
    })";

    score::json::JsonParser json_parser;
    auto parse_res = json_parser.FromBuffer(json_content);
    ASSERT_TRUE(parse_res.has_value());
    auto root = std::move(parse_res).value();

    ConfigParser parser;
    auto result = parser.Parse(root);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ::dds::DdsGwError::InvalidConfigurationValue);
    EXPECT_EQ(result.error().UserMessage(), "Unsupported default_representation; must be XCDR1 or XCDR2");
}

TEST(ConfigParserTest, RejectInvalidProviderIdType) {
    const std::string json_content = R"({
      "provider_id": "not_an_integer",
      "ipc": { "channel_name": "dds_gateway_ipc" },
      "dataTypes": [],
      "mwcomToDdsRoutes": []
    })";

    score::json::JsonParser json_parser;
    auto parse_res = json_parser.FromBuffer(json_content);
    ASSERT_TRUE(parse_res.has_value());
    auto root = std::move(parse_res).value();

    ConfigParser parser;
    auto result = parser.Parse(root);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ::dds::DdsGwError::InvalidConfigurationValue);
    EXPECT_EQ(result.error().UserMessage(), "'provider_id' must be a valid uint16 integer");
}

TEST(ConfigParserTest, RejectZeroProviderId) {
    const std::string json_content = R"({
      "provider_id": 0,
      "ipc": { "channel_name": "dds_gateway_ipc" },
      "dataTypes": [],
      "mwcomToDdsRoutes": []
    })";

    score::json::JsonParser json_parser;
    auto parse_res = json_parser.FromBuffer(json_content);
    ASSERT_TRUE(parse_res.has_value());
    auto root = std::move(parse_res).value();

    ConfigParser parser;
    auto result = parser.Parse(root);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ::dds::DdsGwError::InvalidConfigurationValue);
    EXPECT_EQ(result.error().UserMessage(), "'provider_id' must be greater than zero");
}

TEST(ConfigParserTest, RejectNonObjectIpc) {
    const std::string json_content = R"({
      "provider_id": 20001,
      "ipc": "invalid_not_object",
      "dataTypes": [],
      "mwcomToDdsRoutes": []
    })";

    score::json::JsonParser json_parser;
    auto parse_res = json_parser.FromBuffer(json_content);
    ASSERT_TRUE(parse_res.has_value());
    auto root = std::move(parse_res).value();

    ConfigParser parser;
    auto result = parser.Parse(root);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ::dds::DdsGwError::InvalidConfigurationFormat);
    EXPECT_EQ(result.error().UserMessage(), "'ipc' must be a JSON object");
}

TEST(ConfigParserTest, RejectInvalidIpcChannelNameType) {
    const std::string json_content = R"({
      "provider_id": 20001,
      "ipc": { "channel_name": 12345 },
      "dataTypes": [],
      "mwcomToDdsRoutes": []
    })";

    score::json::JsonParser json_parser;
    auto parse_res = json_parser.FromBuffer(json_content);
    ASSERT_TRUE(parse_res.has_value());
    auto root = std::move(parse_res).value();

    ConfigParser parser;
    auto result = parser.Parse(root);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ::dds::DdsGwError::InvalidConfigurationValue);
    EXPECT_EQ(result.error().UserMessage(), "'ipc.channel_name' must be a string");
}

TEST(ConfigParserTest, RejectInvalidIpcMaxMessageBytes) {
    const std::string json_content = R"({
      "provider_id": 20001,
      "ipc": { "channel_name": "dds_ipc", "max_ipc_message_bytes": 0 },
      "dataTypes": [],
      "mwcomToDdsRoutes": []
    })";

    score::json::JsonParser json_parser;
    auto parse_res = json_parser.FromBuffer(json_content);
    ASSERT_TRUE(parse_res.has_value());
    auto root = std::move(parse_res).value();

    ConfigParser parser;
    auto result = parser.Parse(root);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ::dds::DdsGwError::InvalidConfigurationValue);
    EXPECT_EQ(result.error().UserMessage(), "'ipc.max_ipc_message_bytes' must be greater than zero");
}

TEST(ConfigParserTest, RejectInvalidIpcMinSlotsPerService) {
    const std::string json_content = R"({
      "provider_id": 20001,
      "ipc": { "channel_name": "dds_ipc", "min_slots_per_service": 0 },
      "dataTypes": [],
      "mwcomToDdsRoutes": []
    })";

    score::json::JsonParser json_parser;
    auto parse_res = json_parser.FromBuffer(json_content);
    ASSERT_TRUE(parse_res.has_value());
    auto root = std::move(parse_res).value();

    ConfigParser parser;
    auto result = parser.Parse(root);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ::dds::DdsGwError::InvalidConfigurationValue);
    EXPECT_EQ(result.error().UserMessage(), "'ipc.min_slots_per_service' must be greater than zero");
}

TEST(ConfigParserTest, RejectMissingDomainIds) {
    const std::string json_content = R"({
      "provider_id": 20001,
      "ipc": { "channel_name": "dds_gateway_ipc" },
      "dataTypes": [
        { "id": "TypeA", "dds_type_name": "TypeA", "default_representation": "XCDR1",
          "typeDefinition": [ { "name": "field", "kind": "uint8" } ] }
      ],
      "mwcomToDdsRoutes": [
        { "instance_specifier": "app/A", "service_id": 1, "instance_id": 1,
          "events": [ { "event_id": 1, "event_name": "Ev1", "data_type_id": "TypeA",
            "dds_endpoint": { "topic_name": "topic1" } } ] }
      ]
    })";

    score::json::JsonParser json_parser;
    auto parse_res = json_parser.FromBuffer(json_content);
    ASSERT_TRUE(parse_res.has_value());
    auto root = std::move(parse_res).value();

    ConfigParser parser;
    auto result = parser.Parse(root);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ::dds::DdsGwError::MissingRequiredField);
    EXPECT_EQ(result.error().UserMessage(), "Endpoint missing required 'domain_ids'");
}

TEST(ConfigParserTest, ParseDisabledExplicitServiceDiscoverySuccess) {
    const std::string json_content = R"({
      "provider_id": 20001,
      "explicitServiceDiscovery": {
        "enabled": false
      },
      "ipc": { "channel_name": "dds_gateway_ipc" },
      "dataTypes": [
        { "id": "TypeA", "dds_type_name": "TypeA", "default_representation": "XCDR1",
          "typeDefinition": [ { "name": "field", "kind": "uint8" } ] }
      ],
      "mwcomToDdsRoutes": [
        { "instance_specifier": "app/A", "service_id": 1, "instance_id": 1,
          "events": [ { "event_id": 1, "event_name": "Ev1", "data_type_id": "TypeA",
            "dds_endpoint": { "domain_ids": [0], "topic_name": "topic1" } } ] }
      ]
    })";

    score::json::JsonParser json_parser;
    auto parse_res = json_parser.FromBuffer(json_content);
    ASSERT_TRUE(parse_res.has_value());
    auto root = std::move(parse_res).value();

    ConfigParser parser;
    auto result = parser.Parse(root);
    ASSERT_TRUE(result.has_value());
    EXPECT_TRUE(result.value().config.explicit_service_discovery.has_value());
    EXPECT_FALSE(result.value().config.explicit_service_discovery->enabled);
    EXPECT_EQ(result.value().capacity.admin_topics, 0U);
}

TEST(ConfigParserTest, RejectExplicitServiceDiscoveryMissingDomainAdminTopic) {
    const std::string json_content = R"({
      "provider_id": 20001,
      "explicitServiceDiscovery": {
        "enabled": true,
        "admin_topics": [ { "domain_id": 1, "admin_topic": "admin/topic" } ]
      },
      "ipc": { "channel_name": "dds_gateway_ipc" },
      "dataTypes": [
        { "id": "TypeA", "dds_type_name": "TypeA", "default_representation": "XCDR1",
          "typeDefinition": [ { "name": "field", "kind": "uint8" } ] }
      ],
      "mwcomToDdsRoutes": [
        { "instance_specifier": "app/A", "service_id": 1, "instance_id": 1,
          "events": [ { "event_id": 1, "event_name": "Ev1", "data_type_id": "TypeA",
            "dds_endpoint": { "domain_ids": [0], "topic_name": "topic1" } } ] }
      ]
    })";

    score::json::JsonParser json_parser;
    auto parse_res = json_parser.FromBuffer(json_content);
    ASSERT_TRUE(parse_res.has_value());
    auto root = std::move(parse_res).value();

    ConfigParser parser;
    auto result = parser.Parse(root);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ::dds::DdsGwError::InvalidConfigurationValue);
}

TEST(ConfigParserTest, RejectDuplicateDomainInAdminTopics) {
    const std::string json_content = R"({
      "provider_id": 20001,
      "explicitServiceDiscovery": {
        "enabled": true,
        "admin_topics": [
          { "domain_id": 0, "admin_topic": "admin/topic1" },
          { "domain_id": 0, "admin_topic": "admin/topic2" }
        ]
      },
      "ipc": { "channel_name": "dds_gateway_ipc" },
      "dataTypes": [
        { "id": "TypeA", "dds_type_name": "TypeA", "default_representation": "XCDR1",
          "typeDefinition": [ { "name": "field", "kind": "uint8" } ] }
      ],
      "mwcomToDdsRoutes": [
        { "instance_specifier": "app/A", "service_id": 1, "instance_id": 1,
          "events": [ { "event_id": 1, "event_name": "Ev1", "data_type_id": "TypeA",
            "dds_endpoint": { "domain_ids": [0], "topic_name": "topic1" } } ] }
      ]
    })";

    score::json::JsonParser json_parser;
    auto parse_res = json_parser.FromBuffer(json_content);
    ASSERT_TRUE(parse_res.has_value());
    auto root = std::move(parse_res).value();

    ConfigParser parser;
    auto result = parser.Parse(root);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ::dds::DdsGwError::InvalidConfigurationValue);
    EXPECT_EQ(result.error().UserMessage(), "Duplicate domain_id found in 'admin_topics'");
}

} // namespace dds_gateway::config::test
