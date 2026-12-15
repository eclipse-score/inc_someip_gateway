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

#include "score/dds_gateway/include/ddsd/DdsPublishService.h"
#include "score/dds_gateway/include/ddsd/DdsdTopology.h"

#include "Mocks.h"

namespace dds_gateway::ddsd::test {

class DdsPublishServiceTest : public ::testing::Test {
protected:
    config::ParsedConfig config_;
    DomainMap domains_;
    TopicMap topics_;
    runtime::RuntimeCapacity capacity_{};

    void SetUp() override {
        config_.local_provider_id = 1U;
        capacity_.mwcom_to_dds_routes = 16U;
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

    void AddRoute(service::ServiceId service_id, service::InstanceId instance_id, service::EventId event_id,
                  std::vector<uint32_t> domain_ids, const std::string& topic_name = "TestTopic") {
        config::RouteInfo route{};
        route.service = service::ServiceKey{service_id, instance_id};
        route.event_id = event_id;
        config::DdsEndpoint dest{};
        dest.domain_ids = std::move(domain_ids);
        dest.topic_name = topic_name;
        route.dds_dest = dest;
        config_.mwcom_to_dds_routes.push_back(std::move(route));
    }
};

TEST_F(DdsPublishServiceTest, Create_EmptyRoutesCreatesServiceSafely) {
    auto result = DdsPublishService::Create(config_, domains_, topics_, capacity_);
    ASSERT_TRUE(result.has_value());
    EXPECT_NE(result.value(), nullptr);
}

TEST_F(DdsPublishServiceTest, Create_MissingDdsDest_SkipsRouteButStillSucceeds) {
    config::RouteInfo route{};
    route.service = service::ServiceKey{1, 1};
    route.event_id = 1;
    config_.mwcom_to_dds_routes.push_back(std::move(route));

    auto result = DdsPublishService::Create(config_, domains_, topics_, capacity_);
    ASSERT_TRUE(result.has_value());
    EXPECT_NE(result.value(), nullptr);
}

TEST_F(DdsPublishServiceTest, OnGatewayMessage_ValidRoute_CallsWriteCdr) {
    AddDomain(7);
    AddTopic(7, "FooTopic");
    AddRoute(8002, 1, 1, {7}, "FooTopic");

    auto mock_writer = std::make_unique<MockDdsDataWriter>();
    auto* writer_ptr = mock_writer.get();

    auto* publisher = dynamic_cast<MockDdsPublisher*>(domains_[7].publisher.get());
    ASSERT_NE(publisher, nullptr);
    EXPECT_CALL(*publisher, create_datawriter(::testing::_, ::testing::_))
        .WillOnce(::testing::Return(::testing::ByMove(
            score::Result<std::unique_ptr<dds::IDdsDataWriter>>(std::move(mock_writer)))));

    auto result = DdsPublishService::Create(config_, domains_, topics_, capacity_);
    ASSERT_TRUE(result.has_value());
    auto service = std::move(result).value();

    std::uint8_t payload_bytes[4] = {0x01, 0x02, 0x03, 0x04};
    service::ByteView payload{payload_bytes, sizeof(payload_bytes)};

    EXPECT_CALL(*writer_ptr, write_cdr(payload.data, payload.size))
        .WillOnce(::testing::Return(dds::DdsStatus::Ok));

    service->OnGatewayMessage(config_.local_provider_id, service::ServiceKey{8002, 1}, 1, payload);
}

TEST_F(DdsPublishServiceTest, OnGatewayMessage_MultipleWritersForSameRoute_AllReceiveWrite) {
    AddDomain(1);
    AddDomain(2);
    AddTopic(1, "FooTopic");
    AddTopic(2, "FooTopic");
    AddRoute(8002, 1, 1, {1, 2}, "FooTopic");

    auto writer1 = std::make_unique<MockDdsDataWriter>();
    auto writer2 = std::make_unique<MockDdsDataWriter>();
    auto* writer1_ptr = writer1.get();
    auto* writer2_ptr = writer2.get();

    auto* pub1 = dynamic_cast<MockDdsPublisher*>(domains_[1].publisher.get());
    auto* pub2 = dynamic_cast<MockDdsPublisher*>(domains_[2].publisher.get());
    EXPECT_CALL(*pub1, create_datawriter(::testing::_, ::testing::_))
        .WillOnce(::testing::Return(::testing::ByMove(
            score::Result<std::unique_ptr<dds::IDdsDataWriter>>(std::move(writer1)))));
    EXPECT_CALL(*pub2, create_datawriter(::testing::_, ::testing::_))
        .WillOnce(::testing::Return(::testing::ByMove(
            score::Result<std::unique_ptr<dds::IDdsDataWriter>>(std::move(writer2)))));

    auto result = DdsPublishService::Create(config_, domains_, topics_, capacity_);
    ASSERT_TRUE(result.has_value());
    auto service = std::move(result).value();

    std::uint8_t payload_bytes[4] = {0xAA, 0xBB, 0xCC, 0xDD};
    service::ByteView payload{payload_bytes, sizeof(payload_bytes)};

    EXPECT_CALL(*writer1_ptr, write_cdr(payload.data, payload.size))
        .WillOnce(::testing::Return(dds::DdsStatus::Ok));
    EXPECT_CALL(*writer2_ptr, write_cdr(payload.data, payload.size))
        .WillOnce(::testing::Return(dds::DdsStatus::Ok));

    service->OnGatewayMessage(config_.local_provider_id, service::ServiceKey{8002, 1}, 1, payload);
}

TEST_F(DdsPublishServiceTest, OnGatewayMessage_InvalidRoute_DropsMessageWithoutCrashing) {
    AddDomain(7);
    AddTopic(7, "FooTopic");
    AddRoute(8002, 1, 1, {7}, "FooTopic");

    auto mock_writer = std::make_unique<MockDdsDataWriter>();
    auto* writer_ptr = mock_writer.get();

    auto* publisher = dynamic_cast<MockDdsPublisher*>(domains_[7].publisher.get());
    EXPECT_CALL(*publisher, create_datawriter(::testing::_, ::testing::_))
        .WillOnce(::testing::Return(::testing::ByMove(
            score::Result<std::unique_ptr<dds::IDdsDataWriter>>(std::move(mock_writer)))));

    auto result = DdsPublishService::Create(config_, domains_, topics_, capacity_);
    ASSERT_TRUE(result.has_value());
    auto service = std::move(result).value();

    std::uint8_t payload_bytes[4] = {0x01, 0x02, 0x03, 0x04};
    service::ByteView payload{payload_bytes, sizeof(payload_bytes)};

    EXPECT_CALL(*writer_ptr, write_cdr(::testing::_, ::testing::_)).Times(0);

    // Wrong provider
    service->OnGatewayMessage(999U, service::ServiceKey{8002, 1}, 1, payload);
    // Wrong service
    service->OnGatewayMessage(config_.local_provider_id, service::ServiceKey{9999, 1}, 1, payload);
    // Wrong event
    service->OnGatewayMessage(config_.local_provider_id, service::ServiceKey{8002, 1}, 99, payload);
}

TEST_F(DdsPublishServiceTest, OnGatewayMessage_ShortPayload_Drops) {
    AddDomain(7);
    AddTopic(7, "FooTopic");
    AddRoute(8002, 1, 1, {7}, "FooTopic");

    auto mock_writer = std::make_unique<MockDdsDataWriter>();
    auto* writer_ptr = mock_writer.get();

    auto* publisher = dynamic_cast<MockDdsPublisher*>(domains_[7].publisher.get());
    EXPECT_CALL(*publisher, create_datawriter(::testing::_, ::testing::_))
        .WillOnce(::testing::Return(::testing::ByMove(
            score::Result<std::unique_ptr<dds::IDdsDataWriter>>(std::move(mock_writer)))));

    auto result = DdsPublishService::Create(config_, domains_, topics_, capacity_);
    ASSERT_TRUE(result.has_value());
    auto service = std::move(result).value();

    std::uint8_t short_bytes[3] = {0x01, 0x02, 0x03};
    service::ByteView payload{short_bytes, sizeof(short_bytes)};

    EXPECT_CALL(*writer_ptr, write_cdr(::testing::_, ::testing::_)).Times(0);
    service->OnGatewayMessage(config_.local_provider_id, service::ServiceKey{8002, 1}, 1, payload);
}

TEST_F(DdsPublishServiceTest, OnGatewayMessage_WriterReturnsError_DoesNotThrow) {
    AddDomain(7);
    AddTopic(7, "FooTopic");
    AddRoute(8002, 1, 1, {7}, "FooTopic");

    auto mock_writer = std::make_unique<MockDdsDataWriter>();
    auto* writer_ptr = mock_writer.get();

    auto* publisher = dynamic_cast<MockDdsPublisher*>(domains_[7].publisher.get());
    EXPECT_CALL(*publisher, create_datawriter(::testing::_, ::testing::_))
        .WillOnce(::testing::Return(::testing::ByMove(
            score::Result<std::unique_ptr<dds::IDdsDataWriter>>(std::move(mock_writer)))));

    auto result = DdsPublishService::Create(config_, domains_, topics_, capacity_);
    ASSERT_TRUE(result.has_value());
    auto service = std::move(result).value();

    std::uint8_t payload_bytes[4] = {0x01, 0x02, 0x03, 0x04};
    service::ByteView payload{payload_bytes, sizeof(payload_bytes)};

    EXPECT_CALL(*writer_ptr, write_cdr(payload.data, payload.size))
        .WillOnce(::testing::Return(dds::DdsStatus::Error));

    EXPECT_NO_THROW(service->OnGatewayMessage(config_.local_provider_id, service::ServiceKey{8002, 1}, 1, payload));
}

TEST_F(DdsPublishServiceTest, StopAndDrain_RejectsSubsequentMessages) {
    AddDomain(7);
    AddTopic(7, "FooTopic");
    AddRoute(8002, 1, 1, {7}, "FooTopic");

    auto mock_writer = std::make_unique<MockDdsDataWriter>();
    auto* writer_ptr = mock_writer.get();

    auto* publisher = dynamic_cast<MockDdsPublisher*>(domains_[7].publisher.get());
    EXPECT_CALL(*publisher, create_datawriter(::testing::_, ::testing::_))
        .WillOnce(::testing::Return(::testing::ByMove(
            score::Result<std::unique_ptr<dds::IDdsDataWriter>>(std::move(mock_writer)))));

    auto result = DdsPublishService::Create(config_, domains_, topics_, capacity_);
    ASSERT_TRUE(result.has_value());
    auto service = std::move(result).value();

    EXPECT_TRUE(service->StopAndDrain().has_value());

    std::uint8_t payload_bytes[4] = {0x01, 0x02, 0x03, 0x04};
    service::ByteView payload{payload_bytes, sizeof(payload_bytes)};

    EXPECT_CALL(*writer_ptr, write_cdr(::testing::_, ::testing::_)).Times(0);
    service->OnGatewayMessage(config_.local_provider_id, service::ServiceKey{8002, 1}, 1, payload);
}

} // namespace dds_gateway::ddsd::test
