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
#include <gmock/gmock.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <chrono>
#include <thread>

#include "score/dds_gateway/include/gatewayd/MwComToDdsService.h"
#include "score/dds_gateway/include/error/DdsGwError.h"
#include "score/mw/com/impl/generic_skeleton.h"
#include "score/mw/com/impl/generic_proxy.h"

namespace dds_gateway::service {
namespace test {

// =========================================================================
// MOCK CLASSES
// =========================================================================

class MockTransportSender : public dds_gateway::network::TransportSender {
public:
    class MockSampleHandle : public SampleHandle {
    public:
        MockSampleHandle() {
            buffer_.resize(1024);
            payload = PayloadView(reinterpret_cast<std::byte*>(buffer_.data()), buffer_.size());
        }
    private:
        std::vector<char> buffer_;
    };

    MOCK_METHOD(score::Result<SampleHandlePtr>, Allocate, (), (noexcept, override));
    MOCK_METHOD(score::Result<void>, Send, (SampleHandlePtr sample), (noexcept, override));
    MOCK_METHOD(score::Result<void>, SetServiceAvailable, (std::uint16_t provider_id, std::uint16_t service_id, std::uint16_t instance_id, bool is_available), (noexcept, override));
    MOCK_METHOD(bool, IsReady, (), (const, noexcept, override));
    MOCK_METHOD(std::size_t, MaxPayloadBytes, (), (const, noexcept, override));
};

class MockSerializer : public dds::ISerializer {
public:
    MOCK_METHOD(score::Result<size_t>, serialize, (const score::mw::com::SamplePtr<void>&, const dds::IDataType&, void*, size_t), (override));
};

class MockServiceStatePublisher : public IServiceStatePublisher {
public:
    MOCK_METHOD(void, publish_local_service_available, (uint16_t provider_id, uint16_t service_id, uint16_t instance_id), (override));
    MOCK_METHOD(void, publish_local_service_unavailable, (uint16_t provider_id, uint16_t service_id, uint16_t instance_id), (override));
};

// =========================================================================
// INITIALIZATION THREAD GROUP TESTS
// =========================================================================

TEST(InitializationThreadGroupTest, ThreadGroupStartsAndJoinsSuccessful) {
    InitializationThreadGroup group;
    std::atomic<int> counter{0};

    bool started1 = group.Start([&]() {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        counter++;
    });

    bool started2 = group.Start([&]() {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        counter++;
    });

    EXPECT_TRUE(started1);
    EXPECT_TRUE(started2);

    group.JoinAll();
    EXPECT_EQ(counter.load(), 2);
}

TEST(InitializationThreadGroupTest, ThreadGroupReturnsFalseWhenStopping) {
    InitializationThreadGroup group;
    std::atomic<int> counter{0};

    bool started1 = group.Start([&]() {
        counter++;
    });
    EXPECT_TRUE(started1);

    group.JoinAll();

    // Start after JoinAll should return false
    bool started2 = group.Start([&]() {
        counter++;
    });
    EXPECT_FALSE(started2);
    EXPECT_EQ(counter.load(), 1);
}

// =========================================================================
// MW COM TO DDS SERVICE TEST FIXTURE
// =========================================================================

class MwComToDdsServiceTest : public ::testing::Test {
protected:
    static void SetUpTestSuite() {
        std::filesystem::create_directory("etc");
        std::ofstream f("etc/mw_com_config.json");
        f << R"({
  "global": {  
    "applicationID": 12345 
  },  
  "serviceTypes": [
    {
      "serviceTypeName": "/gateway/destination/VehicleSpeed",
      "version": {
        "major": 1,
        "minor": 0
      },
      "bindings": [
        {
          "binding": "SHM",
          "serviceId": 8002,
          "events": [
            {
              "eventName": "SpeedEvent",
              "eventId": 1
            }
          ]
        }
      ]
    }
  ],
  "serviceInstances": [
    {
      "instanceSpecifier": "VehicleData/Speed",
      "serviceTypeName": "/gateway/destination/VehicleSpeed",
      "version": {
        "major": 1,
        "minor": 0
      },
      "instances": [
        {
          "instanceId": 1,
          "asil-level": "QM",
          "binding": "SHM",
          "events": [
            {
              "eventName": "SpeedEvent",
              "numberOfSampleSlots": 10,
              "maxSubscribers": 3
            }
          ]
        }
      ]
    }
  ]
})";
        f.flush();
    }

    MockTransportSender mock_transport_;
    MockSerializer mock_serializer_;
    MockServiceStatePublisher mock_publisher_;
    std::shared_ptr<InitializationThreadGroup> thread_group_{std::make_shared<InitializationThreadGroup>()};

    TypeRegistry type_registry_ = []() {
        auto result = BuildTypeRegistry(dds::config::ParsedConfig{});
        return std::move(result).value();
    }();

    std::vector<std::unique_ptr<MwToDdsService>> instances_;
};

// =========================================================================
// MW TO DDS SERVICE TESTS
// =========================================================================

TEST_F(MwComToDdsServiceTest, CreateAsyncAllHandlesEmptyRoutes) {
    dds::config::ParsedConfig config;
    auto result = MwToDdsService::CreateAsyncAll(
        config, mock_transport_, mock_serializer_, type_registry_,
        instances_, thread_group_, mock_publisher_, 1U);

    ASSERT_TRUE(result.has_value());
    EXPECT_TRUE(instances_.empty());
}

TEST_F(MwComToDdsServiceTest, CreateAsyncAllSkipsRoutesWithoutSource) {
    dds::config::ParsedConfig config;
    
    // Add a route that has no source
    dds::config::RouteInfo route;
    route.service_id = 8002;
    route.instance_id = 1;
    route.data_type_id = "some_dummy_type";
    config.mwcom_to_dds_routes.push_back(route);

    auto result = MwToDdsService::CreateAsyncAll(
        config, mock_transport_, mock_serializer_, type_registry_,
        instances_, thread_group_, mock_publisher_, 1U);

    ASSERT_TRUE(result.has_value());
    EXPECT_TRUE(instances_.empty());
}

TEST_F(MwComToDdsServiceTest, CreateAsyncAllReturnsErrorOnInvalidSpecifier) {
    dds::config::ParsedConfig config;
    
    // Add a route with an invalid empty instance specifier
    dds::config::RouteInfo route;
    route.service_id = 8002;
    route.instance_id = 1;
    route.data_type_id = "some_dummy_type";
    route.mwcom_source = dds::config::MwcomEndpointInfo{ "", "SpeedEvent" };
    config.mwcom_to_dds_routes.push_back(route);

    auto result = MwToDdsService::CreateAsyncAll(
        config, mock_transport_, mock_serializer_, type_registry_,
        instances_, thread_group_, mock_publisher_, 1U);

    ASSERT_FALSE(result.has_value());
}

TEST_F(MwComToDdsServiceTest, CreateAsyncAllStartsServiceDiscoveryAndLolaLifecycle) {
    // 1. Setup ParsedConfig using JSON parsing to get correct DataTypes and layout metadata
    std::string json_content = R"({
      "provider_id": 1,
      "limits": {
        "max_types": 10,
        "max_fields_per_type": 10,
        "max_routes": 10,
        "max_mwcom_sample_bytes": 1024
      },
      "ipc": {
        "channel_name": "dds_gateway_ipc",
        "max_ipc_message_bytes": 32768,
        "slot_size": 65536,
        "slot_count": 8,
        "gatewayd_to_ddsd_shm": "/dds_gw_to_ddsd",
        "ddsd_to_gatewayd_shm": "/dds_gw_to_gatewayd"
      },
      "dataTypes": [
        {
          "id": "VehicleSpeed",
          "dds_type_name": "vehicledata::VehicleSpeed",
          "default_representation": "XCDR1",
          "typeDefinition": [
            {
              "name": "speed_kmh",
              "kind": "float32"
            }
          ]
        }
      ],
      "mwcomToDdsRoutes": [
        {
          "instance_specifier": "VehicleData/Speed",
          "service_id": 8002,
          "instance_id": 1,
          "events": [
            {
              "event_id": 1,
              "event_name": "SpeedEvent",
              "data_type_id": "VehicleSpeed",
              "queue_depth": 1,
              "destination": { "domain_ids": [1], "topic_name": "Test/Speed" }
            }
          ]
        }
      ],
      "ddsToMwcomRoutes": []
    })";

    score::json::JsonParser json_parser;
    auto parse_res = json_parser.FromBuffer(json_content);
    ASSERT_TRUE(parse_res.has_value());
    auto json_root = std::move(parse_res).value();

    dds::config::ConfigParser parser;
    auto config_res = parser.parse(json_root);
    ASSERT_TRUE(config_res.has_value());
    auto config = std::move(config_res).value();

    // Build the authentic TypeRegistry
    auto type_registry_res = BuildTypeRegistry(config);
    ASSERT_TRUE(type_registry_res.has_value());
    auto type_registry = std::move(type_registry_res).value();

    // 2. Call CreateAsyncAll. It will spawn a find-service callback.
    // Expectations:
    // When we offer the service, publish_local_service_available should be called.
    EXPECT_CALL(mock_publisher_, publish_local_service_available(1U, 8002, 1))
        .Times(::testing::AtLeast(1));

    auto result = MwToDdsService::CreateAsyncAll(
        config, mock_transport_, mock_serializer_, type_registry,
        instances_, thread_group_, mock_publisher_, 1U);

    ASSERT_TRUE(result.has_value());
    ASSERT_EQ(instances_.size(), 1U);

    // 3. Create and Offer matching GenericSkeleton to trigger find callback
    auto specifier_result = score::mw::com::InstanceSpecifier::Create("VehicleData/Speed");
    ASSERT_TRUE(specifier_result.has_value());

    const auto* data_type = type_registry.Find("VehicleSpeed");
    ASSERT_NE(data_type, nullptr);

    score::containers::NonRelocatableVector<score::mw::com::EventInfo> element_events(1);
    score::mw::com::EventInfo event_info;
    event_info.name = "SpeedEvent";
    event_info.data_type_meta_info = data_type->mwcom_size_info();
    element_events.emplace_back(event_info);

    score::mw::com::GenericSkeletonServiceElementInfo service_element_info;
    service_element_info.events = element_events;

    auto skeleton_result = score::mw::com::GenericSkeleton::Create(specifier_result.value(), service_element_info);
    ASSERT_TRUE(skeleton_result.has_value());
    auto skeleton = std::move(skeleton_result).value();

    // Start offering
    auto offer_result = skeleton.OfferService();
    ASSERT_TRUE(offer_result.has_value());

    // Wait a brief moment to let discovery callback execute and create proxy asynchronously
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    // Verify proxy was successfully created in the vector
    EXPECT_NE(instances_[0], nullptr);

    // 4. Test sample transmission from Skeleton to MwToDdsService
    // Set expectations for OnLocalSample:
    // We expect Allocate to be called, returning our MockSampleHandle.
    auto mock_sample = std::make_unique<MockTransportSender::MockSampleHandle>();

    EXPECT_CALL(mock_transport_, Allocate())
        .WillOnce(::testing::Return(score::Result<network::TransportSender::SampleHandlePtr>(std::move(mock_sample))));

    EXPECT_CALL(mock_serializer_, serialize(::testing::_, ::testing::_, ::testing::_, ::testing::_))
        .WillOnce(::testing::Return(score::Result<size_t>(4U)));

    EXPECT_CALL(mock_transport_, Send(::testing::_))
        .WillOnce(::testing::Invoke([](network::TransportSender::SampleHandlePtr sample) {
            EXPECT_EQ(sample->provider_id, 1U);
            EXPECT_EQ(sample->service_id, 8002);
            EXPECT_EQ(sample->instance_id, 1);
            EXPECT_EQ(sample->event_id, 1);
            EXPECT_EQ(sample->payload_size, 4U);
            return score::Result<void>{};
        }));

    // Get the skeleton event and send a sample
    auto events = skeleton.GetEvents();
    auto event_it = events.find("SpeedEvent");
    ASSERT_NE(event_it, events.cend());
    auto& generic_skeleton_event = const_cast<score::mw::com::GenericSkeletonEvent&>(event_it->second);

    auto maybe_alloc_sample = generic_skeleton_event.Allocate();
    ASSERT_TRUE(maybe_alloc_sample.has_value());
    auto alloc_sample = std::move(maybe_alloc_sample).value();

    generic_skeleton_event.Send(std::move(alloc_sample));

    // Let background thread process sample forwarding
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    // 5. Test service withdrawal / crash (SD-023)
    // When we stop offering, we expect publish_local_service_unavailable to be called.
    EXPECT_CALL(mock_publisher_, publish_local_service_unavailable(1U, 8002, 1))
        .Times(::testing::AtLeast(1));

    skeleton.StopOfferService();

    // Let the callback execute
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    // Cleanup
    thread_group_->JoinAll();
    // Test body completed!
}

TEST_F(MwComToDdsServiceTest, OnLocalSample_AllocationFailure) {
    // 1. Setup config
    std::string json_content = R"({
      "provider_id": 1,
      "limits": {
        "max_types": 10,
        "max_fields_per_type": 10,
        "max_routes": 10,
        "max_mwcom_sample_bytes": 1024
      },
      "ipc": {
        "channel_name": "dds_gateway_ipc",
        "max_ipc_message_bytes": 32768,
        "slot_size": 65536,
        "slot_count": 8,
        "gatewayd_to_ddsd_shm": "/dds_gw_to_ddsd",
        "ddsd_to_gatewayd_shm": "/dds_gw_to_gatewayd"
      },
      "dataTypes": [
        {
          "id": "VehicleSpeed",
          "dds_type_name": "vehicledata::VehicleSpeed",
          "default_representation": "XCDR1",
          "typeDefinition": [
            {
              "name": "speed_kmh",
              "kind": "float32"
            }
          ]
        }
      ],
      "mwcomToDdsRoutes": [
        {
          "instance_specifier": "VehicleData/Speed",
          "service_id": 8002,
          "instance_id": 1,
          "events": [
            {
              "event_id": 1,
              "event_name": "SpeedEvent",
              "data_type_id": "VehicleSpeed",
              "queue_depth": 1,
              "destination": { "domain_ids": [1], "topic_name": "Test/Speed" }
            }
          ]
        }
      ],
      "ddsToMwcomRoutes": []
    })";

    score::json::JsonParser json_parser;
    auto parse_res = json_parser.FromBuffer(json_content);
    ASSERT_TRUE(parse_res.has_value());
    auto json_root = std::move(parse_res).value();

    dds::config::ConfigParser parser;
    auto config_res = parser.parse(json_root);
    ASSERT_TRUE(config_res.has_value());
    auto config = std::move(config_res).value();

    auto type_registry_res = BuildTypeRegistry(config);
    ASSERT_TRUE(type_registry_res.has_value());
    auto type_registry = std::move(type_registry_res).value();

    // Spawn a find-service callback.
    EXPECT_CALL(mock_publisher_, publish_local_service_available(1U, 8002, 1))
        .Times(::testing::AtLeast(1));

    auto result = MwToDdsService::CreateAsyncAll(
        config, mock_transport_, mock_serializer_, type_registry,
        instances_, thread_group_, mock_publisher_, 1U);

    ASSERT_TRUE(result.has_value());
    ASSERT_EQ(instances_.size(), 1U);

    // Create and Offer matching GenericSkeleton to trigger find callback
    auto specifier_result = score::mw::com::InstanceSpecifier::Create("VehicleData/Speed");
    ASSERT_TRUE(specifier_result.has_value());

    const auto* data_type = type_registry.Find("VehicleSpeed");
    ASSERT_NE(data_type, nullptr);

    score::containers::NonRelocatableVector<score::mw::com::EventInfo> element_events(1);
    score::mw::com::EventInfo event_info;
    event_info.name = "SpeedEvent";
    event_info.data_type_meta_info = data_type->mwcom_size_info();
    element_events.emplace_back(event_info);

    score::mw::com::GenericSkeletonServiceElementInfo service_element_info;
    service_element_info.events = element_events;

    auto skeleton_result = score::mw::com::GenericSkeleton::Create(specifier_result.value(), service_element_info);
    ASSERT_TRUE(skeleton_result.has_value());
    auto skeleton = std::move(skeleton_result).value();

    auto offer_result = skeleton.OfferService();
    ASSERT_TRUE(offer_result.has_value());

    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    EXPECT_NE(instances_[0], nullptr);

    // Force Allocate() to fail
    EXPECT_CALL(mock_transport_, Allocate())
        .WillOnce(::testing::Return(score::MakeUnexpected(dds::DdsGwError::BadParameter)));

    // Send a sample
    auto events = skeleton.GetEvents();
    auto event_it = events.find("SpeedEvent");
    ASSERT_NE(event_it, events.cend());
    auto& generic_skeleton_event = const_cast<score::mw::com::GenericSkeletonEvent&>(event_it->second);

    auto maybe_alloc_sample = generic_skeleton_event.Allocate();
    ASSERT_TRUE(maybe_alloc_sample.has_value());
    auto alloc_sample = std::move(maybe_alloc_sample).value();

    generic_skeleton_event.Send(std::move(alloc_sample));

    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    EXPECT_CALL(mock_publisher_, publish_local_service_unavailable(1U, 8002, 1))
        .Times(::testing::AtLeast(1));
    skeleton.StopOfferService();
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    thread_group_->JoinAll();
}

TEST_F(MwComToDdsServiceTest, OnLocalSample_SerializationFailure) {
    // 1. Setup config (same JSON)
    std::string json_content = R"({
      "provider_id": 1,
      "limits": {
        "max_types": 10,
        "max_fields_per_type": 10,
        "max_routes": 10,
        "max_mwcom_sample_bytes": 1024
      },
      "ipc": {
        "channel_name": "dds_gateway_ipc",
        "max_ipc_message_bytes": 32768,
        "slot_size": 65536,
        "slot_count": 8,
        "gatewayd_to_ddsd_shm": "/dds_gw_to_ddsd",
        "ddsd_to_gatewayd_shm": "/dds_gw_to_gatewayd"
      },
      "dataTypes": [
        {
          "id": "VehicleSpeed",
          "dds_type_name": "vehicledata::VehicleSpeed",
          "default_representation": "XCDR1",
          "typeDefinition": [
            {
              "name": "speed_kmh",
              "kind": "float32"
            }
          ]
        }
      ],
      "mwcomToDdsRoutes": [
        {
          "instance_specifier": "VehicleData/Speed",
          "service_id": 8002,
          "instance_id": 1,
          "events": [
            {
              "event_id": 1,
              "event_name": "SpeedEvent",
              "data_type_id": "VehicleSpeed",
              "queue_depth": 1,
              "destination": { "domain_ids": [1], "topic_name": "Test/Speed" }
            }
          ]
        }
      ],
      "ddsToMwcomRoutes": []
    })";

    score::json::JsonParser json_parser;
    auto parse_res = json_parser.FromBuffer(json_content);
    ASSERT_TRUE(parse_res.has_value());
    auto json_root = std::move(parse_res).value();

    dds::config::ConfigParser parser;
    auto config_res = parser.parse(json_root);
    ASSERT_TRUE(config_res.has_value());
    auto config = std::move(config_res).value();

    auto type_registry_res = BuildTypeRegistry(config);
    ASSERT_TRUE(type_registry_res.has_value());
    auto type_registry = std::move(type_registry_res).value();

    EXPECT_CALL(mock_publisher_, publish_local_service_available(1U, 8002, 1))
        .Times(::testing::AtLeast(1));

    auto result = MwToDdsService::CreateAsyncAll(
        config, mock_transport_, mock_serializer_, type_registry,
        instances_, thread_group_, mock_publisher_, 1U);

    ASSERT_TRUE(result.has_value());

    auto specifier_result = score::mw::com::InstanceSpecifier::Create("VehicleData/Speed");
    ASSERT_TRUE(specifier_result.has_value());

    const auto* data_type = type_registry.Find("VehicleSpeed");
    ASSERT_NE(data_type, nullptr);

    score::containers::NonRelocatableVector<score::mw::com::EventInfo> element_events(1);
    score::mw::com::EventInfo event_info;
    event_info.name = "SpeedEvent";
    event_info.data_type_meta_info = data_type->mwcom_size_info();
    element_events.emplace_back(event_info);

    score::mw::com::GenericSkeletonServiceElementInfo service_element_info;
    service_element_info.events = element_events;

    auto skeleton_result = score::mw::com::GenericSkeleton::Create(specifier_result.value(), service_element_info);
    ASSERT_TRUE(skeleton_result.has_value());
    auto skeleton = std::move(skeleton_result).value();

    auto offer_result = skeleton.OfferService();
    ASSERT_TRUE(offer_result.has_value());

    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    EXPECT_NE(instances_[0], nullptr);

    // Setup Allocate to succeed but Serialize to fail
    auto mock_sample = std::make_unique<MockTransportSender::MockSampleHandle>();
    EXPECT_CALL(mock_transport_, Allocate())
        .WillOnce(::testing::Return(score::Result<network::TransportSender::SampleHandlePtr>(std::move(mock_sample))));

    EXPECT_CALL(mock_serializer_, serialize(::testing::_, ::testing::_, ::testing::_, ::testing::_))
        .WillOnce(::testing::Return(score::MakeUnexpected(dds::DdsGwError::BadParameter)));

    auto events = skeleton.GetEvents();
    auto event_it = events.find("SpeedEvent");
    ASSERT_NE(event_it, events.cend());
    auto& generic_skeleton_event = const_cast<score::mw::com::GenericSkeletonEvent&>(event_it->second);

    auto maybe_alloc_sample = generic_skeleton_event.Allocate();
    ASSERT_TRUE(maybe_alloc_sample.has_value());
    auto alloc_sample = std::move(maybe_alloc_sample).value();

    generic_skeleton_event.Send(std::move(alloc_sample));

    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    EXPECT_CALL(mock_publisher_, publish_local_service_unavailable(1U, 8002, 1))
        .Times(::testing::AtLeast(1));
    skeleton.StopOfferService();
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    thread_group_->JoinAll();
}

TEST_F(MwComToDdsServiceTest, OnLocalSample_SendFailure) {
    // 1. Setup config (same JSON)
    std::string json_content = R"({
      "provider_id": 1,
      "limits": {
        "max_types": 10,
        "max_fields_per_type": 10,
        "max_routes": 10,
        "max_mwcom_sample_bytes": 1024
      },
      "ipc": {
        "channel_name": "dds_gateway_ipc",
        "max_ipc_message_bytes": 32768,
        "slot_size": 65536,
        "slot_count": 8,
        "gatewayd_to_ddsd_shm": "/dds_gw_to_ddsd",
        "ddsd_to_gatewayd_shm": "/dds_gw_to_gatewayd"
      },
      "dataTypes": [
        {
          "id": "VehicleSpeed",
          "dds_type_name": "vehicledata::VehicleSpeed",
          "default_representation": "XCDR1",
          "typeDefinition": [
            {
              "name": "speed_kmh",
              "kind": "float32"
            }
          ]
        }
      ],
      "mwcomToDdsRoutes": [
        {
          "instance_specifier": "VehicleData/Speed",
          "service_id": 8002,
          "instance_id": 1,
          "events": [
            {
              "event_id": 1,
              "event_name": "SpeedEvent",
              "data_type_id": "VehicleSpeed",
              "queue_depth": 1,
              "destination": { "domain_ids": [1], "topic_name": "Test/Speed" }
            }
          ]
        }
      ],
      "ddsToMwcomRoutes": []
    })";

    score::json::JsonParser json_parser;
    auto parse_res = json_parser.FromBuffer(json_content);
    ASSERT_TRUE(parse_res.has_value());
    auto json_root = std::move(parse_res).value();

    dds::config::ConfigParser parser;
    auto config_res = parser.parse(json_root);
    ASSERT_TRUE(config_res.has_value());
    auto config = std::move(config_res).value();

    auto type_registry_res = BuildTypeRegistry(config);
    ASSERT_TRUE(type_registry_res.has_value());
    auto type_registry = std::move(type_registry_res).value();

    EXPECT_CALL(mock_publisher_, publish_local_service_available(1U, 8002, 1))
        .Times(::testing::AtLeast(1));

    auto result = MwToDdsService::CreateAsyncAll(
        config, mock_transport_, mock_serializer_, type_registry,
        instances_, thread_group_, mock_publisher_, 1U);

    ASSERT_TRUE(result.has_value());

    auto specifier_result = score::mw::com::InstanceSpecifier::Create("VehicleData/Speed");
    ASSERT_TRUE(specifier_result.has_value());

    const auto* data_type = type_registry.Find("VehicleSpeed");
    ASSERT_NE(data_type, nullptr);

    score::containers::NonRelocatableVector<score::mw::com::EventInfo> element_events(1);
    score::mw::com::EventInfo event_info;
    event_info.name = "SpeedEvent";
    event_info.data_type_meta_info = data_type->mwcom_size_info();
    element_events.emplace_back(event_info);

    score::mw::com::GenericSkeletonServiceElementInfo service_element_info;
    service_element_info.events = element_events;

    auto skeleton_result = score::mw::com::GenericSkeleton::Create(specifier_result.value(), service_element_info);
    ASSERT_TRUE(skeleton_result.has_value());
    auto skeleton = std::move(skeleton_result).value();

    auto offer_result = skeleton.OfferService();
    ASSERT_TRUE(offer_result.has_value());

    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    EXPECT_NE(instances_[0], nullptr);

    // Setup Allocate and Serialize to succeed, but Send to fail
    auto mock_sample = std::make_unique<MockTransportSender::MockSampleHandle>();
    EXPECT_CALL(mock_transport_, Allocate())
        .WillOnce(::testing::Return(score::Result<network::TransportSender::SampleHandlePtr>(std::move(mock_sample))));

    EXPECT_CALL(mock_serializer_, serialize(::testing::_, ::testing::_, ::testing::_, ::testing::_))
        .WillOnce(::testing::Return(score::Result<size_t>(4U)));

    EXPECT_CALL(mock_transport_, Send(::testing::_))
        .WillOnce(::testing::Return(score::MakeUnexpected(dds::DdsGwError::BadParameter)));

    auto events = skeleton.GetEvents();
    auto event_it = events.find("SpeedEvent");
    ASSERT_NE(event_it, events.cend());
    auto& generic_skeleton_event = const_cast<score::mw::com::GenericSkeletonEvent&>(event_it->second);

    auto maybe_alloc_sample = generic_skeleton_event.Allocate();
    ASSERT_TRUE(maybe_alloc_sample.has_value());
    auto alloc_sample = std::move(maybe_alloc_sample).value();

    generic_skeleton_event.Send(std::move(alloc_sample));

    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    EXPECT_CALL(mock_publisher_, publish_local_service_unavailable(1U, 8002, 1))
        .Times(::testing::AtLeast(1));
    skeleton.StopOfferService();
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    thread_group_->JoinAll();
}

TEST_F(MwComToDdsServiceTest, CreateAsyncAll_NullThreadGroup) {
    dds::config::ParsedConfig dummy_config;
    std::vector<std::unique_ptr<MwToDdsService>> dummy_instances;
    auto result = MwToDdsService::CreateAsyncAll(
        dummy_config, mock_transport_, mock_serializer_, type_registry_,
        dummy_instances, nullptr, mock_publisher_, 1U);
    EXPECT_FALSE(result.has_value());
}

TEST_F(MwComToDdsServiceTest, CreateAsyncAll_InvalidSpecifier) {
    std::string json_content = R"({
      "provider_id": 1,
      "limits": {
        "max_types": 10,
        "max_fields_per_type": 10,
        "max_routes": 10,
        "max_mwcom_sample_bytes": 1024
      },
      "ipc": {
        "channel_name": "dds_gateway_ipc",
        "max_ipc_message_bytes": 32768,
        "slot_size": 65536,
        "slot_count": 8,
        "gatewayd_to_ddsd_shm": "/dds_gw_to_ddsd",
        "ddsd_to_gatewayd_shm": "/dds_gw_to_gatewayd"
      },
      "dataTypes": [
        {
          "id": "VehicleSpeed",
          "dds_type_name": "vehicledata::VehicleSpeed",
          "default_representation": "XCDR1",
          "typeDefinition": [
            {
              "name": "speed_kmh",
              "kind": "float32"
            }
          ]
        }
      ],
      "mwcomToDdsRoutes": [
        {
          "instance_specifier": " ", 
          "service_id": 8002,
          "instance_id": 1,
          "events": [
            {
              "event_id": 1,
              "event_name": "SpeedEvent",
              "data_type_id": "VehicleSpeed",
              "destination": { "domain_ids": [1], "topic_name": "Test/Speed" }
            }
          ]
        }
      ],
      "ddsToMwcomRoutes": []
    })";

    score::json::JsonParser json_parser;
    auto parse_res = json_parser.FromBuffer(json_content);
    ASSERT_TRUE(parse_res.has_value());
    auto json_root = std::move(parse_res).value();

    dds::config::ConfigParser parser;
    auto config_res = parser.parse(json_root);
    ASSERT_TRUE(config_res.has_value());
    auto config = std::move(config_res).value();

    std::vector<std::unique_ptr<MwToDdsService>> dummy_instances;
    auto result = MwToDdsService::CreateAsyncAll(
        config, mock_transport_, mock_serializer_, type_registry_,
        dummy_instances, thread_group_, mock_publisher_, 1U);
    EXPECT_FALSE(result.has_value());
}

} // namespace test
} // namespace dds_gateway::service