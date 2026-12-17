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

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include "score/dds_gateway/include/ddsd/DdsSubscribeService.h"
#include "score/dds_gateway/include/ddsd/DdsdTopology.h"
#include "score/dds_gateway/include/ddsd/SocomSampleSink.h"
#include "score/dds_gateway/include/error/DdsGwError.h"

#include "Mocks.h"

namespace dds_gateway::ddsd::test {

class DdsSubscribeServiceTest : public ::testing::Test {
protected:
    config::ParsedConfig config_;
    DomainMap domains_;
    TopicMap topics_;
    MockSocomControl mock_socom_control_;
    MockTransportSender mock_transport_;
    runtime::RuntimeCapacity capacity_{};

    void SetUp() override {
        config_.local_provider_id = 1U;
        capacity_.dds_to_mwcom_routes = 16U;
    }

    void AddDomain(uint32_t domain_id) {
        DomainContext ctx;
        ctx.domain_id = domain_id;
        ctx.participant = std::make_unique<MockDdsParticipant>();
        ctx.publisher = std::make_unique<MockDdsPublisher>();
        ctx.subscriber = std::make_unique<MockDdsSubscriber>();
        domains_.emplace(domain_id, std::move(ctx));
    }

    void AddTopic(uint32_t domain_id, const std::string& name) {
        topics_.emplace(TopicKey(domain_id, name), std::make_shared<MockDdsTopic>(name));
    }

    void AddRemoteService(service::ServiceId service_id, service::InstanceId instance_id, service::ProviderId expected_provider) {
        config::ServiceGroup group{};
        group.key = service::ServiceKey{service_id, instance_id};
        group.expected_provider_id = expected_provider;
        config_.remote_services.push_back(group);
    }

    void AddRoute(service::ServiceId service_id, service::InstanceId instance_id, service::EventId event_id,
                  std::vector<uint32_t> domain_ids, const std::string& topic_name = "TestTopic") {
        config::RouteInfo route{};
        route.service = service::ServiceKey{service_id, instance_id};
        route.event_id = event_id;
        config::DdsEndpoint src{};
        src.domain_ids = std::move(domain_ids);
        src.topic_name = topic_name;
        route.dds_source = src;
        config_.dds_to_mwcom_routes.push_back(std::move(route));
    }
};

TEST_F(DdsSubscribeServiceTest, Create_EmptyRoutesCreatesServiceSafely) {
    auto result = DdsSubscribeService::Create(config_, domains_, topics_, mock_socom_control_, mock_transport_, capacity_);
    ASSERT_TRUE(result.has_value());
    EXPECT_NE(result.value(), nullptr);
}

TEST_F(DdsSubscribeServiceTest, Create_MissingExpectedProviderId_Fails) {
    config::ServiceGroup group{};
    group.key = service::ServiceKey{100, 1};
    // expected_provider_id left nullopt
    config_.remote_services.push_back(group);

    auto result = DdsSubscribeService::Create(config_, domains_, topics_, mock_socom_control_, mock_transport_, capacity_);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ::dds::DdsGwError::BadParameter);
}

TEST_F(DdsSubscribeServiceTest, Create_ResolveServiceFails_PropagatesError) {
    AddRemoteService(100, 1, 20002U);

    EXPECT_CALL(mock_socom_control_, ResolveService(config_.local_provider_id, 100, 1, network::TransportDirection::kDdsToMwcom))
        .WillOnce(::testing::Return(score::MakeUnexpected(dds::DdsGwError::OutOfResources)));

    auto result = DdsSubscribeService::Create(config_, domains_, topics_, mock_socom_control_, mock_transport_, capacity_);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ::dds::DdsGwError::OutOfResources);
}

TEST_F(DdsSubscribeServiceTest, Create_ValidRoute_SetsSinkOnReader) {
    AddRemoteService(100, 1, 20002U);
    AddDomain(7);
    AddTopic(7, "TestTopic");
    AddRoute(100, 1, 1, {7}, "TestTopic");

    EXPECT_CALL(mock_socom_control_, ResolveService(config_.local_provider_id, 100, 1, network::TransportDirection::kDdsToMwcom))
        .Times(2) // Once for remote_services, once for route
        .WillRepeatedly(::testing::Return(42U));

    auto mock_reader = std::make_unique<MockDdsDataReader>();
    auto* reader_ptr = mock_reader.get();

    auto* sub = dynamic_cast<MockDdsSubscriber*>(domains_[7].subscriber.get());
    ASSERT_NE(sub, nullptr);
    EXPECT_CALL(*sub, create_datareader(::testing::_, ::testing::_))
        .WillOnce(::testing::Return(::testing::ByMove(
            score::Result<std::unique_ptr<dds::IDdsDataReader>>(std::move(mock_reader)))));

    EXPECT_CALL(*reader_ptr, SetSerializedSampleSink(::testing::_))
        .WillOnce(::testing::Return(score::Result<void>{}));

    auto result = DdsSubscribeService::Create(config_, domains_, topics_, mock_socom_control_, mock_transport_, capacity_);
    ASSERT_TRUE(result.has_value());
    EXPECT_NE(result.value(), nullptr);
}

TEST_F(DdsSubscribeServiceTest, Create_MissingDomainOrTopic_ReturnsNotInitialized) {
    AddRemoteService(100, 1, 20002U);
    AddRoute(100, 1, 1, {99}, "NonExistentTopic"); // Domain 99 doesn't exist

    EXPECT_CALL(mock_socom_control_, ResolveService(config_.local_provider_id, 100, 1, network::TransportDirection::kDdsToMwcom))
        .Times(2)
        .WillRepeatedly(::testing::Return(42U));

    auto result = DdsSubscribeService::Create(config_, domains_, topics_, mock_socom_control_, mock_transport_, capacity_);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ::dds::DdsGwError::NotInitialized);
}

TEST_F(DdsSubscribeServiceTest, StopAndDrain_CallsStopCallbacksOnAllReaders) {
    AddRemoteService(100, 1, 20002U);
    AddDomain(7);
    AddTopic(7, "TestTopic");
    AddRoute(100, 1, 1, {7}, "TestTopic");

    EXPECT_CALL(mock_socom_control_, ResolveService(::testing::_, ::testing::_, ::testing::_, ::testing::_))
        .Times(2)
        .WillRepeatedly(::testing::Return(42U));

    auto mock_reader = std::make_unique<MockDdsDataReader>();
    auto* reader_ptr = mock_reader.get();

    auto* sub = dynamic_cast<MockDdsSubscriber*>(domains_[7].subscriber.get());
    EXPECT_CALL(*sub, create_datareader(::testing::_, ::testing::_))
        .WillOnce(::testing::Return(::testing::ByMove(
            score::Result<std::unique_ptr<dds::IDdsDataReader>>(std::move(mock_reader)))));

    EXPECT_CALL(*reader_ptr, SetSerializedSampleSink(::testing::_))
        .WillOnce(::testing::Return(score::Result<void>{}));

    auto result = DdsSubscribeService::Create(config_, domains_, topics_, mock_socom_control_, mock_transport_, capacity_);
    ASSERT_TRUE(result.has_value());
    auto service = std::move(result).value();

    EXPECT_CALL(*reader_ptr, StopCallbacksAndDrain())
        .WillRepeatedly(::testing::Return(score::Result<void>{}));

    EXPECT_TRUE(service->StopAndDrain().has_value());
}

// =========================================================================
// SocomSampleSink unit tests
// =========================================================================

TEST(SocomSampleSinkTest, Acquire_PayloadExceedsMaxPayload_ReturnsOutOfResources) {
    MockTransportSender transport;
    SocomSampleSink sink(transport, 10U, 1U);

    EXPECT_CALL(transport, MaxPayloadBytes(10U))
        .WillOnce(::testing::Return(128U));

    ::dds::ISerializedSampleSink::Buffer buffer{};
    auto status = sink.Acquire(256U, buffer); // 256 > 128
    EXPECT_EQ(status, ::dds::DdsStatus::OutOfResources);
    EXPECT_EQ(buffer.data, nullptr);
}

TEST(SocomSampleSinkTest, Acquire_AllocateFails_ReturnsOutOfResources) {
    MockTransportSender transport;
    SocomSampleSink sink(transport, 10U, 1U);

    EXPECT_CALL(transport, MaxPayloadBytes(10U))
        .WillOnce(::testing::Return(512U));

    EXPECT_CALL(transport, Allocate(10U, 1U))
        .WillOnce([]() -> score::Result<network::TransportSample> {
            return score::MakeUnexpected(dds::DdsGwError::OutOfResources);
        });

    ::dds::ISerializedSampleSink::Buffer buffer{};
    auto status = sink.Acquire(100U, buffer);
    EXPECT_EQ(status, ::dds::DdsStatus::OutOfResources);
    EXPECT_EQ(buffer.data, nullptr);
}

TEST(SocomSampleSinkTest, Commit_WithoutAcquire_ReturnsBadParameter) {
    MockTransportSender transport;
    SocomSampleSink sink(transport, 10U, 1U);

    auto status = sink.Commit(50U);
    EXPECT_EQ(status, ::dds::DdsStatus::BadParameter);
}

TEST(SocomSampleSinkTest, Abort_ClearsExpected) {
    MockTransportSender transport;
    SocomSampleSink sink(transport, 10U, 1U);

    sink.Abort();
    auto status = sink.Commit(10U);
    EXPECT_EQ(status, ::dds::DdsStatus::BadParameter);
}

} // namespace dds_gateway::ddsd::test
