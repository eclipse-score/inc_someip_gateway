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
#include "score/dds_gateway/include/error/DdsGwError.h"
#include "score/dds_gateway/include/network/GatewayTransport.h"

#include "Mocks.h"

namespace dds_gateway::ddsd::test {

// =========================================================================
// TEST FIXTURE
// =========================================================================

class DdsSubscribeServiceTest : public ::testing::Test {
protected:
    MockTransportSender mock_transport_;

    void SetUp() override {
        ON_CALL(mock_transport_, MaxPayloadBytes()).WillByDefault(::testing::Return(1024));
    }
};

// =========================================================================
// TEST CASES: OnDdsSampleAvailable (the free-function trampoline)
// =========================================================================

TEST_F(DdsSubscribeServiceTest, OnDdsSampleAvailable_DropsSampleExceedingMaxPayload) {
    RouteContext context{1, 100, 1, 1, &mock_transport_};

    std::vector<std::uint8_t> huge_data(2048, 0xFF);
    dds::SerializedSampleView view;
    view.data = huge_data.data();
    view.size = huge_data.size();

    EXPECT_CALL(mock_transport_, Allocate()).Times(0);
    EXPECT_CALL(mock_transport_, Send(::testing::_)).Times(0);

    auto status = OnDdsSampleAvailable(&context, &view, 1);
    EXPECT_EQ(status, dds::DdsStatus::Ok);
}

TEST_F(DdsSubscribeServiceTest, OnDdsSampleAvailable_AllocatesAndSendsValidSample) {
    RouteContext context{1, 8002, 1, 5, &mock_transport_};

    std::vector<std::uint8_t> valid_data(256, 0xAA);
    dds::SerializedSampleView view;
    view.data = valid_data.data();
    view.size = valid_data.size();

    EXPECT_CALL(mock_transport_, Allocate())
        .WillOnce([&]() -> score::Result<network::TransportSender::SampleHandlePtr> {
            return std::make_unique<TestSampleHandle>(view.size);
        });

    EXPECT_CALL(mock_transport_, Send(::testing::_))
        .WillOnce([&](network::TransportSender::SampleHandlePtr sample) -> score::Result<void> {
            EXPECT_EQ(sample->provider_id, 1);
            EXPECT_EQ(sample->service_id, 8002);
            EXPECT_EQ(sample->instance_id, 1);
            EXPECT_EQ(sample->event_id, 5);
            EXPECT_EQ(sample->payload_size, 256U);
            EXPECT_EQ(sample->payload.data()[0], std::byte{0xAA});
            return {};
        });

    auto status = OnDdsSampleAvailable(&context, &view, 1);
    EXPECT_EQ(status, dds::DdsStatus::Ok);
}

TEST_F(DdsSubscribeServiceTest, OnDdsSampleAvailable_AllocateFails_SkipsSendWithoutCrashing) {
    RouteContext context{1, 8002, 1, 5, &mock_transport_};

    std::vector<std::uint8_t> valid_data(16, 0xAA);
    dds::SerializedSampleView view;
    view.data = valid_data.data();
    view.size = valid_data.size();

    EXPECT_CALL(mock_transport_, Allocate())
        .WillOnce([]() -> score::Result<network::TransportSender::SampleHandlePtr> {
            return score::MakeUnexpected(dds::DdsGwError::OutOfResources);
        });
    EXPECT_CALL(mock_transport_, Send(::testing::_)).Times(0);

    auto status = OnDdsSampleAvailable(&context, &view, 1);
    EXPECT_EQ(status, dds::DdsStatus::Ok);
}

TEST_F(DdsSubscribeServiceTest, OnDdsSampleAvailable_MultipleSamples_AllForwarded) {
    RouteContext context{1, 8002, 1, 5, &mock_transport_};

    std::vector<std::uint8_t> data_a(4, 0x01);
    std::vector<std::uint8_t> data_b(8, 0x02);
    dds::SerializedSampleView views[2];
    views[0].data = data_a.data();
    views[0].size = data_a.size();
    views[1].data = data_b.data();
    views[1].size = data_b.size();

    EXPECT_CALL(mock_transport_, Allocate())
        .Times(2)
        .WillRepeatedly([]() -> score::Result<network::TransportSender::SampleHandlePtr> {
            return std::make_unique<TestSampleHandle>(8);
        });
    EXPECT_CALL(mock_transport_, Send(::testing::_))
        .Times(2)
        .WillRepeatedly(::testing::Return(score::Result<void>{}));

    auto status = OnDdsSampleAvailable(&context, views, 2);
    EXPECT_EQ(status, dds::DdsStatus::Ok);
}

// =========================================================================
// TEST CASES: DdsSubscribeService::Create
// =========================================================================

TEST_F(DdsSubscribeServiceTest, Create_NoRoutes_SucceedsWithNoReaders) {
    dds::config::ParsedConfig config;
    DomainMap domains;
    TopicMap topics;

    auto result = DdsSubscribeService::Create(config, domains, topics, mock_transport_);

    ASSERT_TRUE(result.has_value());
    ASSERT_NE(result.value(), nullptr);
}

TEST_F(DdsSubscribeServiceTest, Create_MissingDdsSource_SkipsRouteButStillSucceeds) {
    dds::config::ParsedConfig config;
    dds::config::RouteInfo route;
    route.service_id = 1;
    route.instance_id = 1;
    route.event_id = 1;
    // route.dds_source intentionally left empty.
    config.dds_to_mwcom_routes.push_back(route);

    DomainMap domains;
    TopicMap topics;

    auto result = DdsSubscribeService::Create(config, domains, topics, mock_transport_);

    ASSERT_TRUE(result.has_value());
    ASSERT_NE(result.value(), nullptr);
}

TEST_F(DdsSubscribeServiceTest, Create_BuildsReaderAndRoutesSamplesEndToEnd) {
    dds::config::ParsedConfig config;
    config.ipc.gatewayd_provider_id = 20001;

    dds::config::RouteInfo route;
    route.data_type_id = "SomeType";
    route.service_id = 42;
    route.instance_id = 2;
    route.event_id = 9;
    route.queue_depth = 5;
    dds::config::EndpointInfo src;
    src.domain_ids = {3};
    src.topic_name = "Bar";
    route.dds_source = src;
    config.dds_to_mwcom_routes.push_back(route);

    DomainMap domains;
    DomainContext ctx;
    ctx.domain_id = 3;
    ctx.participant = std::make_unique<MockDdsParticipant>();
    ctx.publisher = std::make_unique<MockDdsPublisher>();
    auto subscriber = std::make_unique<MockDdsSubscriber>();
    auto* subscriber_ptr = subscriber.get();
    ctx.subscriber = std::move(subscriber);
    domains.emplace(3, std::move(ctx));

    TopicMap topics;
    auto topic = std::make_shared<MockDdsTopic>();
    topics.emplace(TopicKey(3, "Bar"), topic);

    auto reader_mock = std::make_unique<MockDdsDataReader>();
    auto* reader_ptr = reader_mock.get();
    std::unique_ptr<dds::IDdsDataReader> reader_iface = std::move(reader_mock);
    score::Result<std::unique_ptr<dds::IDdsDataReader>> reader_result(std::move(reader_iface));

    EXPECT_CALL(*subscriber_ptr, create_datareader(::testing::Eq(topic), ::testing::_))
        .WillOnce(::testing::Return(::testing::ByMove(std::move(reader_result))));

    void* captured_ctx = nullptr;
    EXPECT_CALL(*reader_ptr, set_data_available_callback(::testing::Eq(&OnDdsSampleAvailable), ::testing::_))
        .WillOnce(::testing::DoAll(::testing::SaveArg<1>(&captured_ctx), ::testing::Return(score::Result<void>{})));

    auto create_result = DdsSubscribeService::Create(config, domains, topics, mock_transport_);
    ASSERT_TRUE(create_result.has_value());
    ASSERT_NE(create_result.value(), nullptr);
    ASSERT_NE(captured_ctx, nullptr);

    // Drive the RouteContext DdsSubscribeService::Create wired up through the
    // real trampoline, confirming provider_id/service_id/instance_id/event_id
    // were captured correctly and forwarded to the transport.
    EXPECT_CALL(mock_transport_, Allocate())
        .WillOnce([]() -> score::Result<network::TransportSender::SampleHandlePtr> {
            return std::make_unique<TestSampleHandle>(2);
        });
    EXPECT_CALL(mock_transport_, Send(::testing::_))
        .WillOnce([](network::TransportSender::SampleHandlePtr sample) -> score::Result<void> {
            EXPECT_EQ(sample->provider_id, 20001);
            EXPECT_EQ(sample->service_id, 42);
            EXPECT_EQ(sample->instance_id, 2);
            EXPECT_EQ(sample->event_id, 9);
            return {};
        });

    std::uint8_t bytes[2] = {0x11, 0x22};
    dds::SerializedSampleView view;
    view.data = bytes;
    view.size = 2;

    OnDdsSampleAvailable(captured_ctx, &view, 1);
}

TEST_F(DdsSubscribeServiceTest, Create_UnknownDomain_SkipsRouteButStillSucceeds) {
    dds::config::ParsedConfig config;
    dds::config::RouteInfo route;
    route.service_id = 1;
    route.instance_id = 1;
    route.event_id = 1;
    dds::config::EndpointInfo src;
    src.domain_ids = {99}; // No matching domain in `domains` below.
    src.topic_name = "Bar";
    route.dds_source = src;
    config.dds_to_mwcom_routes.push_back(route);

    DomainMap domains; // Empty -- domain 99 was never built.
    TopicMap topics;
    auto topic = std::make_shared<MockDdsTopic>();
    topics.emplace(TopicKey(99, "Bar"), topic);

    auto result = DdsSubscribeService::Create(config, domains, topics, mock_transport_);

    ASSERT_TRUE(result.has_value());
    ASSERT_NE(result.value(), nullptr);
}

} // namespace dds_gateway::ddsd::test