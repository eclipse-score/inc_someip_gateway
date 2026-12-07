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
#include "score/dds_gateway/include/network/GatewayTransport.h"

#include "Mocks.h"

namespace dds_gateway::ddsd::test {

// =========================================================================
// TEST FIXTURE
// =========================================================================

class DdsPublishServiceTest : public ::testing::Test {
protected:
    MockTransportReceiver mock_transport_;

    network::MessageHeader CreateMessageHeader(std::uint16_t provider_id, std::uint16_t service_id,
                                                std::uint16_t instance_id, std::uint16_t event_id) {
        network::MessageHeader header{};
        header.kind = network::MessageHeader::Kind::kRouteData;
        header.provider_id = provider_id;
        header.service_id = service_id;
        header.instance_id = instance_id;
        header.event_id = event_id;
        return header;
    }

    // Mirrors the route-key packing done internally by DdsPublishService.
    std::uint64_t GenerateRouteKey(std::uint16_t service_id, std::uint16_t instance_id, std::uint16_t event_id) {
        return (static_cast<std::uint64_t>(service_id) << 32) |
               (static_cast<std::uint64_t>(instance_id) << 16) |
               event_id;
    }
};

// =========================================================================
// TEST CASES
// =========================================================================

TEST_F(DdsPublishServiceTest, Constructor_RegistersReceiveHandler) {
    DdsPublishService::WriterMap empty_writers;
    DdsPublishService service(mock_transport_, std::move(empty_writers));

    EXPECT_TRUE(mock_transport_.receive_handler_ != nullptr);
}

TEST_F(DdsPublishServiceTest, OnGatewayMessage_ValidRoute_CallsWriteCdr) {
    constexpr std::uint16_t provider_id = 1;
    constexpr std::uint16_t service_id = 8002;
    constexpr std::uint16_t instance_id = 1;
    constexpr std::uint16_t event_id = 1;
    const std::uint64_t route_key = GenerateRouteKey(service_id, instance_id, event_id);

    auto mock_writer = std::make_unique<MockDdsDataWriter>();
    // OnGatewayMessage calls the 2-argument write_cdr overload (no explicit
    // DataRepresentation) -- make sure the matcher's arity picks that one.
    EXPECT_CALL(*mock_writer, write_cdr(::testing::_, 4))
        .WillOnce(::testing::Return(dds::DdsStatus::Ok));

    DdsPublishService::WriterMap writers;
    std::vector<std::unique_ptr<dds::IDdsDataWriter>> writer_list;
    writer_list.push_back(std::move(mock_writer));
    writers.emplace(route_key, std::move(writer_list));

    DdsPublishService service(mock_transport_, std::move(writers));

    auto header = CreateMessageHeader(provider_id, service_id, instance_id, event_id);
    std::vector<std::byte> payload(4, std::byte{0xFF});

    ASSERT_TRUE(mock_transport_.receive_handler_ != nullptr);
    mock_transport_.receive_handler_(header, score::cpp::span<const std::byte>(payload));
}

TEST_F(DdsPublishServiceTest, OnGatewayMessage_MultipleWritersForSameRoute_AllReceiveWrite) {
    // A route_index can fan out to multiple domains -> multiple writers for
    // the same route_key. All of them must be written to.
    constexpr std::uint16_t service_id = 8002;
    constexpr std::uint16_t instance_id = 1;
    constexpr std::uint16_t event_id = 1;
    const std::uint64_t route_key = GenerateRouteKey(service_id, instance_id, event_id);

    auto writer_a = std::make_unique<MockDdsDataWriter>();
    auto writer_b = std::make_unique<MockDdsDataWriter>();
    EXPECT_CALL(*writer_a, write_cdr(::testing::_, 4)).WillOnce(::testing::Return(dds::DdsStatus::Ok));
    EXPECT_CALL(*writer_b, write_cdr(::testing::_, 4)).WillOnce(::testing::Return(dds::DdsStatus::Ok));

    DdsPublishService::WriterMap writers;
    std::vector<std::unique_ptr<dds::IDdsDataWriter>> writer_list;
    writer_list.push_back(std::move(writer_a));
    writer_list.push_back(std::move(writer_b));
    writers.emplace(route_key, std::move(writer_list));

    DdsPublishService service(mock_transport_, std::move(writers));

    auto header = CreateMessageHeader(1, service_id, instance_id, event_id);
    std::vector<std::byte> payload(4, std::byte{0xFF});

    ASSERT_TRUE(mock_transport_.receive_handler_ != nullptr);
    mock_transport_.receive_handler_(header, score::cpp::span<const std::byte>(payload));
}

TEST_F(DdsPublishServiceTest, OnGatewayMessage_InvalidRoute_DropsMessageWithoutCrashing) {
    constexpr std::uint16_t provider_id = 1;
    constexpr std::uint16_t service_id = 9999; // Not present in the WriterMap below.
    constexpr std::uint16_t instance_id = 1;
    constexpr std::uint16_t event_id = 1;

    auto mock_writer = std::make_unique<MockDdsDataWriter>();
    EXPECT_CALL(*mock_writer, write_cdr(::testing::_, ::testing::_)).Times(0);
    EXPECT_CALL(*mock_writer, write_cdr(::testing::_, ::testing::_, ::testing::_)).Times(0);

    DdsPublishService::WriterMap writers;
    std::vector<std::unique_ptr<dds::IDdsDataWriter>> writer_list;
    writer_list.push_back(std::move(mock_writer));
    writers.emplace(GenerateRouteKey(1234, 1, 1), std::move(writer_list)); // Different key.

    DdsPublishService service(mock_transport_, std::move(writers));

    auto header = CreateMessageHeader(provider_id, service_id, instance_id, event_id);
    std::vector<std::byte> payload(4, std::byte{0xFF});

    ASSERT_TRUE(mock_transport_.receive_handler_ != nullptr);
    mock_transport_.receive_handler_(header, score::cpp::span<const std::byte>(payload));
}

TEST_F(DdsPublishServiceTest, OnGatewayMessage_WriterReturnsError_LogsButDoesNotCrash) {
    constexpr std::uint16_t service_id = 8002;
    constexpr std::uint16_t instance_id = 1;
    constexpr std::uint16_t event_id = 1;
    const std::uint64_t route_key = GenerateRouteKey(service_id, instance_id, event_id);

    auto mock_writer = std::make_unique<MockDdsDataWriter>();
    EXPECT_CALL(*mock_writer, write_cdr(::testing::_, 4))
        .WillOnce(::testing::Return(dds::DdsStatus::Error));

    DdsPublishService::WriterMap writers;
    std::vector<std::unique_ptr<dds::IDdsDataWriter>> writer_list;
    writer_list.push_back(std::move(mock_writer));
    writers.emplace(route_key, std::move(writer_list));

    DdsPublishService service(mock_transport_, std::move(writers));

    auto header = CreateMessageHeader(1, service_id, instance_id, event_id);
    std::vector<std::byte> payload(4, std::byte{0xFF});

    ASSERT_TRUE(mock_transport_.receive_handler_ != nullptr);
    // Should not throw/crash even though the writer reports an error.
    EXPECT_NO_THROW(mock_transport_.receive_handler_(header, score::cpp::span<const std::byte>(payload)));
}

TEST_F(DdsPublishServiceTest, CreateAsync_EmptyRoutesCreatesServiceSafely) {
    dds::config::ParsedConfig config;
    DomainMap domains;
    TopicMap topics;
    std::vector<std::unique_ptr<DdsPublishService>> instances;

    auto result = DdsPublishService::CreateAsync(config, domains, topics, instances, mock_transport_);

    ASSERT_TRUE(result.has_value());
    // CreateAsync always constructs and stores exactly one service instance,
    // even when mwcom_to_dds_routes is empty.
    EXPECT_EQ(instances.size(), 1U);
}

TEST_F(DdsPublishServiceTest, CreateAsync_BuildsWriterFromRouteAndForwardsMessages) {
    dds::config::ParsedConfig config;

    dds::config::RouteInfo route;
    route.data_type_id = "SomeType";
    route.service_id = 8002;
    route.instance_id = 1;
    route.event_id = 5;
    route.queue_depth = 1;
    dds::config::EndpointInfo dest;
    dest.domain_ids = {7};
    dest.topic_name = "Foo";
    route.dds_dest = dest;
    config.mwcom_to_dds_routes.push_back(route);

    // Domain 7 has a publisher that will be asked for one writer.
    DomainMap domains;
    DomainContext ctx;
    ctx.domain_id = 7;
    ctx.participant = std::make_unique<MockDdsParticipant>();
    auto publisher = std::make_unique<MockDdsPublisher>();
    auto* publisher_ptr = publisher.get();
    ctx.publisher = std::move(publisher);
    ctx.subscriber = std::make_unique<MockDdsSubscriber>();
    domains.emplace(7, std::move(ctx));

    // Topic "7/Foo" must already exist (built by DdsdTopology::BuildTopics).
    TopicMap topics;
    auto topic = std::make_shared<MockDdsTopic>();
    topics.emplace(TopicKey(7, "Foo"), topic);

    auto writer_mock = std::make_unique<MockDdsDataWriter>();
    auto* writer_ptr = writer_mock.get();
    std::unique_ptr<dds::IDdsDataWriter> writer_iface = std::move(writer_mock);
    score::Result<std::unique_ptr<dds::IDdsDataWriter>> writer_result(std::move(writer_iface));

    EXPECT_CALL(*publisher_ptr, create_datawriter(::testing::Eq(topic), ::testing::_))
        .WillOnce(::testing::Return(::testing::ByMove(std::move(writer_result))));

    std::vector<std::unique_ptr<DdsPublishService>> instances;
    auto result = DdsPublishService::CreateAsync(config, domains, topics, instances, mock_transport_);

    ASSERT_TRUE(result.has_value());
    ASSERT_EQ(instances.size(), 1U);

    // Send a matching gateway message through the transport and confirm it
    // reaches the writer that CreateAsync wired up.
    EXPECT_CALL(*writer_ptr, write_cdr(::testing::_, 3)).WillOnce(::testing::Return(dds::DdsStatus::Ok));

    network::MessageHeader header{};
    header.kind = network::MessageHeader::Kind::kRouteData;
    header.provider_id = 1;
    header.service_id = 8002;
    header.instance_id = 1;
    header.event_id = 5;
    std::vector<std::byte> payload(3, std::byte{0xAB});

    ASSERT_TRUE(mock_transport_.receive_handler_ != nullptr);
    mock_transport_.receive_handler_(header, score::cpp::span<const std::byte>(payload));
}

TEST_F(DdsPublishServiceTest, CreateAsync_MissingDdsDest_SkipsRouteButStillSucceeds) {
    dds::config::ParsedConfig config;

    dds::config::RouteInfo route;
    route.service_id = 1;
    route.instance_id = 1;
    route.event_id = 1;
    // route.dds_dest intentionally left empty.
    config.mwcom_to_dds_routes.push_back(route);

    DomainMap domains;
    TopicMap topics;
    std::vector<std::unique_ptr<DdsPublishService>> instances;

    auto result = DdsPublishService::CreateAsync(config, domains, topics, instances, mock_transport_);

    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(instances.size(), 1U);
}

} // namespace dds_gateway::ddsd::test