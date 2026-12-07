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
#include <memory>

#include "score/dds_gateway/include/gatewayd/DdsToMwService.h"
#include "score/dds_gateway/include/configparser/ConfigParser.h"
#include "score/dds_gateway/include/error/DdsGwError.h"
#include "score/json/json_parser.h"

namespace dds_gateway::service {

// Friend helper class to inspect private state of DdsToMwService
class DdsToMwServiceTestHelper {
public:
    static const std::unordered_set<uint32_t>& GetCurrentlyOfferedSkeletons(const DdsToMwService& service) {
        return service.currently_offered_skeletons_;
    }
    
    static const std::unordered_map<uint32_t, score::mw::com::GenericSkeleton*>& GetSkeletonLookup(const DdsToMwService& service) {
        return service.skeleton_lookup_;
    }
};

namespace test {

class MockTransportReceiver : public dds_gateway::network::TransportReceiver {
public:
    void SetReceiveHandler(ReceiveHandler) noexcept override {}
    void SetLinkStateHandler(LinkStateHandler) noexcept override {}
    void SetAvailabilityHandler(AvailabilityHandler) noexcept override {}
};

class MockDeserializer : public dds::IDeserializer {
public:
    MockDeserializer() {
        ON_CALL(*this, deserialize(::testing::_, ::testing::_, ::testing::_, ::testing::_))
            .WillByDefault(::testing::Return(score::Result<void>{}));
    }
    MOCK_METHOD(score::Result<void>, deserialize, (const void*, size_t, const score::mw::com::SampleAllocateePtr<void>&, const dds::IDataType&), (override));
};

class DdsToMwServiceTest : public ::testing::Test {
protected:
    static void SetUpTestSuite() {
        // Setup local etc/mw_com_config.json so GenericSkeleton::Create can succeed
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

    MockTransportReceiver mock_transport_;
    MockDeserializer mock_deserializer_;
    TypeRegistry type_registry_ = []() {
        auto result = BuildTypeRegistry(dds::config::ParsedConfig{});
        return std::move(result).value();
    }();

    std::unique_ptr<dds::config::ParsedConfig> test_config_;
    std::vector<std::unique_ptr<DdsToMwService>> instances_;

    void SetUp() override {
        // Construct config with matching routes to trigger skeleton creation in DdsToMwService::Create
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
          "mwcomToDdsRoutes": [],
          "ddsToMwcomRoutes": [
            {
              "instance_specifier": "VehicleData/Speed",
              "service_id": 8002,
              "instance_id": 1,
              "events": [
                {
                  "data_type_id": "VehicleSpeed",
                  "event_id": 1,
                  "event_name": "SpeedEvent",
                  "source": {
                    "domain_id": 0,
                    "topic_name": "VehicleSpeedTopic"
                  }
                }
              ]
            }
          ]
        })";

        score::json::JsonParser json_parser;
        auto parse_result = json_parser.FromBuffer(json_content);
        ASSERT_TRUE(parse_result.has_value());
        auto json_root = std::move(parse_result).value();

        dds::config::ConfigParser parser;
        auto config_result = parser.parse(json_root);
        ASSERT_TRUE(config_result.has_value());
        
        // Store config in a unique_ptr to keep its strings and map keys alive during the test lifecycle
        test_config_ = std::make_unique<dds::config::ParsedConfig>(std::move(config_result).value());

        // Build authentic TypeRegistry
        auto type_registry_result = BuildTypeRegistry(*test_config_);
        ASSERT_TRUE(type_registry_result.has_value());
        type_registry_ = std::move(type_registry_result).value();

        // Create the service instance
        auto result = DdsToMwService::Create(*test_config_, mock_deserializer_, type_registry_, instances_, mock_transport_);
        ASSERT_TRUE(result.has_value()) << "DdsToMwService::Create failed: " << result.error().Message();
        ASSERT_EQ(instances_.size(), 1U);
    }

    void TearDown() override {
        // Safe cleanup after each test so state does not carry over to subsequent tests
        if (!instances_.empty() && instances_[0]) {
            instances_[0]->WithdrawAllRemoteServices();
        }
        instances_.clear();
        test_config_.reset();
    }
};

TEST_F(DdsToMwServiceTest, SetRemoteServiceAvailableOffersSkeleton) {
    DdsToMwService& service = *instances_[0];
    uint16_t service_id = 8002;
    uint16_t instance_id = 1;
    uint32_t expected_key = (static_cast<uint32_t>(service_id) << 16) | instance_id;

    // Initially, nothing is offered
    EXPECT_TRUE(DdsToMwServiceTestHelper::GetCurrentlyOfferedSkeletons(service).empty());

    // Mark as available
    service.SetRemoteServiceAvailable(service_id, instance_id);

    // Verify it is cached in offered skeletons
    const auto& offered = dds_gateway::service::DdsToMwServiceTestHelper::GetCurrentlyOfferedSkeletons(service);
    EXPECT_EQ(offered.size(), 1U);
    EXPECT_TRUE(offered.find(expected_key) != offered.end());
}

TEST_F(DdsToMwServiceTest, SuppressDuplicateAvailable) {
    DdsToMwService& service = *instances_[0];
    uint16_t service_id = 8002;
    uint16_t instance_id = 1;

    service.SetRemoteServiceAvailable(service_id, instance_id);
    EXPECT_EQ(DdsToMwServiceTestHelper::GetCurrentlyOfferedSkeletons(service).size(), 1U);

    // Call again to verify duplicate suppression
    service.SetRemoteServiceAvailable(service_id, instance_id);
    EXPECT_EQ(DdsToMwServiceTestHelper::GetCurrentlyOfferedSkeletons(service).size(), 1U);
}

TEST_F(DdsToMwServiceTest, SetRemoteServiceUnavailableStopsSkeleton) {
    DdsToMwService& service = *instances_[0];
    uint16_t service_id = 8002;
    uint16_t instance_id = 1;

    service.SetRemoteServiceAvailable(service_id, instance_id);
    EXPECT_EQ(DdsToMwServiceTestHelper::GetCurrentlyOfferedSkeletons(service).size(), 1U);

    // Mark unavailable
    service.SetRemoteServiceUnavailable(service_id, instance_id);

    // Verify it is removed from currently offered
    EXPECT_TRUE(DdsToMwServiceTestHelper::GetCurrentlyOfferedSkeletons(service).empty());
}

TEST_F(DdsToMwServiceTest, WithdrawAllClearsOfferedCache) {
    DdsToMwService& service = *instances_[0];
    uint16_t service_id = 8002;
    uint16_t instance_id = 1;

    service.SetRemoteServiceAvailable(service_id, instance_id);
    EXPECT_EQ(DdsToMwServiceTestHelper::GetCurrentlyOfferedSkeletons(service).size(), 1U);

    // Simulate link down - withdraw all
    service.WithdrawAllRemoteServices();

    // Verify offered cache is cleared
    EXPECT_TRUE(DdsToMwServiceTestHelper::GetCurrentlyOfferedSkeletons(service).empty());
}

TEST_F(DdsToMwServiceTest, OnDdsMessage_HappyPath) {
    DdsToMwService& service = *instances_[0];

    // Mark remote service available so the local skeleton is dynamically offered,
    // allowing Event::Allocate to succeed and deserialize to be called.
    service.SetRemoteServiceAvailable(8002, 1);

    // LoLa/SOCom static runtime registration tracks skeleton usage, which delays stack deletion at exit.
    ::testing::Mock::AllowLeak(&mock_deserializer_);

    EXPECT_CALL(mock_deserializer_, deserialize(::testing::_, ::testing::_, ::testing::_, ::testing::_))
        .WillOnce(::testing::Return(score::Result<void>{}));

    network::MessageHeader header;
    header.provider_id = 1;
    header.service_id = 8002;
    header.instance_id = 1;
    header.event_id = 1;

    std::vector<std::byte> payload(4, std::byte{0x12});
    service.OnDdsMessage(header, payload);
}

TEST_F(DdsToMwServiceTest, OnDdsMessage_UnconfiguredRoute) {
    DdsToMwService& service = *instances_[0];

    EXPECT_CALL(mock_deserializer_, deserialize(::testing::_, ::testing::_, ::testing::_, ::testing::_))
        .Times(0);

    network::MessageHeader header;
    header.provider_id = 1;
    header.service_id = 9999; // Non-existent service ID
    header.instance_id = 1;
    header.event_id = 1;

    std::vector<std::byte> payload(4, std::byte{0x00});
    service.OnDdsMessage(header, payload);
}

TEST_F(DdsToMwServiceTest, OnDdsMessage_DeserializationFailure) {
    DdsToMwService& service = *instances_[0];

    // Mark remote service available so local skeleton is offered and Allocate succeeds
    service.SetRemoteServiceAvailable(8002, 1);

    EXPECT_CALL(mock_deserializer_, deserialize(::testing::_, ::testing::_, ::testing::_, ::testing::_))
        .WillOnce(::testing::Return(score::MakeUnexpected(dds::DdsGwError::BadParameter)));

    network::MessageHeader header;
    header.provider_id = 1;
    header.service_id = 8002;
    header.instance_id = 1;
    header.event_id = 1;

    std::vector<std::byte> payload(4, std::byte{0x00});
    service.OnDdsMessage(header, payload);
}

TEST_F(DdsToMwServiceTest, Create_EmptyRoutes) {
    dds::config::ParsedConfig empty_config;
    std::vector<std::unique_ptr<DdsToMwService>> local_instances;

    auto result = DdsToMwService::Create(empty_config, mock_deserializer_, type_registry_, local_instances, mock_transport_);
    EXPECT_TRUE(result.has_value());
    EXPECT_TRUE(local_instances.empty());
}

TEST_F(DdsToMwServiceTest, Create_InvalidSpecifier) {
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
      "mwcomToDdsRoutes": [],
      "ddsToMwcomRoutes": [
        {
          "instance_specifier": "", 
          "service_id": 8002,
          "instance_id": 1,
          "events": [
            {
              "data_type_id": "VehicleSpeed",
              "event_id": 1,
              "event_name": "SpeedEvent",
              "source": {
                "domain_id": 0,
                "topic_name": "VehicleSpeedTopic"
              }
            }
          ]
        }
      ]
    })";

    score::json::JsonParser json_parser;
    auto parse_result = json_parser.FromBuffer(json_content);
    ASSERT_TRUE(parse_result.has_value());
    auto json_root = std::move(parse_result).value();

    dds::config::ConfigParser parser;
    auto config_result = parser.parse(json_root);
    ASSERT_TRUE(config_result.has_value());
    auto bad_config = std::move(config_result).value();

    std::vector<std::unique_ptr<DdsToMwService>> local_instances;
    auto result = DdsToMwService::Create(bad_config, mock_deserializer_, type_registry_, local_instances, mock_transport_);
    EXPECT_FALSE(result.has_value());
}

TEST_F(DdsToMwServiceTest, Shutdown_HappyPath) {
    DdsToMwService& service = *instances_[0];
    EXPECT_NO_THROW(service.Shutdown());
}

} // namespace test
} // namespace dds_gateway::service
