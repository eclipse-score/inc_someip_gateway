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

#include <memory>

#include "score/dds_gateway/include/ddsd/admin/AdminTopicCodec.h"
#include "score/dds_gateway/include/ddsd/admin/AdminTopicPublisher.h"

#include "Mocks.h"

namespace dds_gateway::ddsd::admin::test {

using ::dds_gateway::ddsd::test::MockDdsDataWriter;
using ::dds_gateway::ddsd::test::MockDdsParticipant;

// =========================================================================
// TEST FIXTURE
// =========================================================================

class AdminTopicPublisherTest : public ::testing::Test {
protected:
    dds::config::ParsedConfig config_;
    dds_gateway::ddsd::DomainMap domains_;
    AdminTopicContextMap contexts_;

    // Adds one mwcomToDdsRoutes entry with dds_dest fanning out to
    // `domain_ids`, keyed by (config_.ipc.gatewayd_provider_id, service_id,
    // instance_id).
    void AddRoute(uint16_t service_id, uint16_t instance_id, std::vector<uint32_t> domain_ids) {
        dds::config::RouteInfo route;
        route.service_id = service_id;
        route.instance_id = instance_id;
        route.event_id = 1;
        dds::config::EndpointInfo dest;
        dest.domain_ids = std::move(domain_ids);
        dest.topic_name = "Irrelevant";
        route.dds_dest = dest;
        config_.mwcom_to_dds_routes.push_back(route);
    }

    // Registers a bare AdminTopicContext (no real topic/writer/reader
    // needed unless the test cares) so find_admin_topic() can resolve a
    // domain_id to something.
    AdminTopicContext& AddContext(uint32_t domain_id) {
        auto [it, inserted] = contexts_.emplace(domain_id, AdminTopicContext{});
        return it->second;
    }
};

// =========================================================================
// TEST CASES: find_admin_topic
// =========================================================================

TEST_F(AdminTopicPublisherTest, FindAdminTopic_UnknownKey_ReturnsEmpty) {
    AdminTopicPublisher publisher(config_, domains_, contexts_);

    auto result = publisher.find_admin_topic(8002, 1, config_.ipc.gatewayd_provider_id);

    EXPECT_TRUE(result.empty());
}

TEST_F(AdminTopicPublisherTest, FindAdminTopic_IgnoresRoutesWithoutDdsDest) {
    dds::config::RouteInfo route;
    route.service_id = 8002;
    route.instance_id = 1;
    route.event_id = 1;
    // route.dds_dest intentionally left empty.
    config_.mwcom_to_dds_routes.push_back(route);
    AddContext(7);

    AdminTopicPublisher publisher(config_, domains_, contexts_);

    auto result = publisher.find_admin_topic(8002, 1, config_.ipc.gatewayd_provider_id);

    EXPECT_TRUE(result.empty());
}

TEST_F(AdminTopicPublisherTest, FindAdminTopic_MatchedRouteNoContextForDomain_ReturnsEmpty) {
    AddRoute(8002, 1, {7});
    // Deliberately not calling AddContext(7).

    AdminTopicPublisher publisher(config_, domains_, contexts_);

    auto result = publisher.find_admin_topic(8002, 1, config_.ipc.gatewayd_provider_id);

    EXPECT_TRUE(result.empty());
}

TEST_F(AdminTopicPublisherTest, FindAdminTopic_SingleDomain_ReturnsMatchingContext) {
    AddRoute(8002, 1, {7});
    auto& ctx = AddContext(7);

    AdminTopicPublisher publisher(config_, domains_, contexts_);

    auto result = publisher.find_admin_topic(8002, 1, config_.ipc.gatewayd_provider_id);

    ASSERT_EQ(result.size(), 1U);
    EXPECT_EQ(result[0], &ctx);
}

TEST_F(AdminTopicPublisherTest, FindAdminTopic_MultiDomainFanout_ReturnsAllContexts) {
    AddRoute(8002, 1, {1, 2});
    auto& ctx1 = AddContext(1);
    auto& ctx2 = AddContext(2);

    AdminTopicPublisher publisher(config_, domains_, contexts_);

    auto result = publisher.find_admin_topic(8002, 1, config_.ipc.gatewayd_provider_id);

    ASSERT_EQ(result.size(), 2U);
    EXPECT_THAT(result, ::testing::UnorderedElementsAre(&ctx1, &ctx2));
}

TEST_F(AdminTopicPublisherTest, FindAdminTopic_WrongProviderId_ReturnsEmpty) {
    AddRoute(8002, 1, {7});
    AddContext(7);

    AdminTopicPublisher publisher(config_, domains_, contexts_);

    // Key is (gatewayd_provider_id, service_id, instance_id) -- a
    // mismatched provider_id must not match.
    auto result = publisher.find_admin_topic(8002, 1, static_cast<uint16_t>(config_.ipc.gatewayd_provider_id + 1));

    EXPECT_TRUE(result.empty());
}

// =========================================================================
// TEST CASES: prepare_payload
// =========================================================================

TEST_F(AdminTopicPublisherTest, PreparePayload_NoMatchingRoute_ProducesSampleWithEmptyGuid) {
    // No route indexed at all -- prepare_payload logs and continues with an
    // empty guid rather than failing outright.
    AdminTopicPublisher publisher(config_, domains_, contexts_);

    auto payload_result = publisher.prepare_payload(AvailabilityState::kAvailable, 8002, 1,
                                                      config_.ipc.gatewayd_provider_id);

    ASSERT_TRUE(payload_result.has_value());
    auto decoded = DecodeAdminTopicSample(payload_result.value().data(), payload_result.value().size());
    ASSERT_TRUE(decoded.has_value());
    EXPECT_TRUE(decoded.value().guid.empty());
    EXPECT_EQ(decoded.value().state, AvailabilityState::kAvailable);
    EXPECT_EQ(decoded.value().key.service_id, 8002);
    EXPECT_EQ(decoded.value().key.instance_id, 1);
}

TEST_F(AdminTopicPublisherTest, PreparePayload_MatchingRouteWithParticipant_UsesParticipantGuid) {
    AddRoute(8002, 1, {7});
    dds_gateway::ddsd::DomainContext domain_ctx;
    domain_ctx.domain_id = 7;
    auto participant = std::make_unique<MockDdsParticipant>();
    auto* participant_ptr = participant.get();
    domain_ctx.participant = std::move(participant);
    domains_.emplace(7, std::move(domain_ctx));

    EXPECT_CALL(*participant_ptr, get_participant_guid())
        .WillOnce(::testing::Return(std::string("GUID-ABC")));

    AdminTopicPublisher publisher(config_, domains_, contexts_);

    auto payload_result = publisher.prepare_payload(AvailabilityState::kAvailable, 8002, 1,
                                                      config_.ipc.gatewayd_provider_id);

    ASSERT_TRUE(payload_result.has_value());
    auto decoded = DecodeAdminTopicSample(payload_result.value().data(), payload_result.value().size());
    ASSERT_TRUE(decoded.has_value());
    EXPECT_EQ(decoded.value().guid, "GUID-ABC");
}

TEST_F(AdminTopicPublisherTest, PreparePayload_ParticipantGuidFails_LeavesGuidEmptyButStillSucceeds) {
    AddRoute(8002, 1, {7});
    dds_gateway::ddsd::DomainContext domain_ctx;
    domain_ctx.domain_id = 7;
    auto participant = std::make_unique<MockDdsParticipant>();
    auto* participant_ptr = participant.get();
    domain_ctx.participant = std::move(participant);
    domains_.emplace(7, std::move(domain_ctx));

    EXPECT_CALL(*participant_ptr, get_participant_guid())
        .WillOnce([]() -> score::Result<std::string> {
            return score::MakeUnexpected(dds::DdsGwError::Error);
        });

    AdminTopicPublisher publisher(config_, domains_, contexts_);

    auto payload_result = publisher.prepare_payload(AvailabilityState::kAvailable, 8002, 1,
                                                      config_.ipc.gatewayd_provider_id);

    ASSERT_TRUE(payload_result.has_value());
    auto decoded = DecodeAdminTopicSample(payload_result.value().data(), payload_result.value().size());
    ASSERT_TRUE(decoded.has_value());
    EXPECT_TRUE(decoded.value().guid.empty());
}

TEST_F(AdminTopicPublisherTest, PreparePayload_ConsecutiveCallsSameKey_EpochStrictlyIncreases) {
    AdminTopicPublisher publisher(config_, domains_, contexts_);

    auto first = publisher.prepare_payload(AvailabilityState::kAvailable, 8002, 1, config_.ipc.gatewayd_provider_id);
    auto second =
        publisher.prepare_payload(AvailabilityState::kUnavailable, 8002, 1, config_.ipc.gatewayd_provider_id);
    ASSERT_TRUE(first.has_value());
    ASSERT_TRUE(second.has_value());

    auto decoded_first = DecodeAdminTopicSample(first.value().data(), first.value().size());
    auto decoded_second = DecodeAdminTopicSample(second.value().data(), second.value().size());
    ASSERT_TRUE(decoded_first.has_value());
    ASSERT_TRUE(decoded_second.has_value());

    EXPECT_GT(decoded_second.value().epoch, decoded_first.value().epoch);
}

TEST_F(AdminTopicPublisherTest, PreparePayload_DifferentKeys_EpochsTrackedIndependently) {
    AdminTopicPublisher publisher(config_, domains_, contexts_);

    // Advance key (8002,1) twice, then read key (9,2) for the first time --
    // its epoch should not have been perturbed by the other key's calls.
    (void)publisher.prepare_payload(AvailabilityState::kAvailable, 8002, 1, config_.ipc.gatewayd_provider_id);
    (void)publisher.prepare_payload(AvailabilityState::kAvailable, 8002, 1, config_.ipc.gatewayd_provider_id);
    auto other = publisher.prepare_payload(AvailabilityState::kAvailable, 9, 2, config_.ipc.gatewayd_provider_id);
    ASSERT_TRUE(other.has_value());

    auto first_of_key1 =
        publisher.prepare_payload(AvailabilityState::kAvailable, 8002, 1, config_.ipc.gatewayd_provider_id);
    ASSERT_TRUE(first_of_key1.has_value());

    auto decoded_other = DecodeAdminTopicSample(other.value().data(), other.value().size());
    auto decoded_key1_third_call = DecodeAdminTopicSample(first_of_key1.value().data(), first_of_key1.value().size());
    ASSERT_TRUE(decoded_other.has_value());
    ASSERT_TRUE(decoded_key1_third_call.has_value());

    // key (9,2)'s first-ever epoch must be strictly less than key (8002,1)'s
    // THIRD call, since (8002,1) has been advanced twice more.
    EXPECT_LT(decoded_other.value().epoch, decoded_key1_third_call.value().epoch);
}

// =========================================================================
// TEST CASES: publish_payload_to_topic
// =========================================================================

TEST_F(AdminTopicPublisherTest, PublishPayloadToTopic_NoWriter_ReturnsError) {
    AdminTopicPublisher publisher(config_, domains_, contexts_);
    AdminTopicContext ctx; // writer left null.

    auto result = publisher.publish_payload_to_topic(ctx, {0x00, 0x01, 0x02});

    EXPECT_FALSE(result.has_value());
}

TEST_F(AdminTopicPublisherTest, PublishPayloadToTopic_WriteCdrFails_ReturnsError) {
    AdminTopicPublisher publisher(config_, domains_, contexts_);
    AdminTopicContext ctx;
    auto writer = std::make_unique<MockDdsDataWriter>();
    EXPECT_CALL(*writer, write_cdr(::testing::_, ::testing::_))
        .WillOnce(::testing::Return(dds::DdsStatus::Error));
    ctx.writer = std::move(writer);

    std::vector<std::uint8_t> payload{0x00, 0x01, 0x02};
    auto result = publisher.publish_payload_to_topic(ctx, payload);

    EXPECT_FALSE(result.has_value());
}

TEST_F(AdminTopicPublisherTest, PublishPayloadToTopic_Success_WritesFullPayload) {
    AdminTopicPublisher publisher(config_, domains_, contexts_);
    AdminTopicContext ctx;
    auto writer = std::make_unique<MockDdsDataWriter>();
    EXPECT_CALL(*writer, write_cdr(::testing::_, 3)).WillOnce(::testing::Return(dds::DdsStatus::Ok));
    ctx.writer = std::move(writer);

    std::vector<std::uint8_t> payload{0x00, 0x01, 0x02};
    auto result = publisher.publish_payload_to_topic(ctx, payload);

    EXPECT_TRUE(result.has_value());
}

// =========================================================================
// TEST CASES: PublishAvailability
// =========================================================================

TEST_F(AdminTopicPublisherTest, PublishAvailability_NoMatchedDomain_ReturnsError) {
    AdminTopicPublisher publisher(config_, domains_, contexts_);

    auto result = publisher.PublishAvailability(8002, 1, config_.ipc.gatewayd_provider_id,
                                                  AvailabilityState::kAvailable);

    EXPECT_FALSE(result.has_value());
}

TEST_F(AdminTopicPublisherTest, PublishAvailability_SingleDomainSucceeds_ReturnsOk) {
    AddRoute(8002, 1, {7});
    auto& ctx = AddContext(7);
    auto writer = std::make_unique<MockDdsDataWriter>();
    EXPECT_CALL(*writer, write_cdr(::testing::_, ::testing::_)).WillOnce(::testing::Return(dds::DdsStatus::Ok));
    ctx.writer = std::move(writer);

    AdminTopicPublisher publisher(config_, domains_, contexts_);

    auto result = publisher.PublishAvailability(8002, 1, config_.ipc.gatewayd_provider_id,
                                                  AvailabilityState::kAvailable);

    EXPECT_TRUE(result.has_value());
}

TEST_F(AdminTopicPublisherTest, PublishAvailability_SomeDomainsFailSomeSucceed_ReturnsOk) {
    AddRoute(8002, 1, {1, 2});
    auto& ctx1 = AddContext(1);
    auto& ctx2 = AddContext(2);

    auto failing_writer = std::make_unique<MockDdsDataWriter>();
    EXPECT_CALL(*failing_writer, write_cdr(::testing::_, ::testing::_))
        .WillOnce(::testing::Return(dds::DdsStatus::Error));
    ctx1.writer = std::move(failing_writer);

    auto ok_writer = std::make_unique<MockDdsDataWriter>();
    EXPECT_CALL(*ok_writer, write_cdr(::testing::_, ::testing::_)).WillOnce(::testing::Return(dds::DdsStatus::Ok));
    ctx2.writer = std::move(ok_writer);

    AdminTopicPublisher publisher(config_, domains_, contexts_);

    auto result = publisher.PublishAvailability(8002, 1, config_.ipc.gatewayd_provider_id,
                                                  AvailabilityState::kAvailable);

    // At least one domain succeeded -> overall Ok.
    EXPECT_TRUE(result.has_value());
}

TEST_F(AdminTopicPublisherTest, PublishAvailability_AllDomainsFail_ReturnsError) {
    AddRoute(8002, 1, {1, 2});
    auto& ctx1 = AddContext(1);
    auto& ctx2 = AddContext(2);

    auto writer1 = std::make_unique<MockDdsDataWriter>();
    EXPECT_CALL(*writer1, write_cdr(::testing::_, ::testing::_)).WillOnce(::testing::Return(dds::DdsStatus::Error));
    ctx1.writer = std::move(writer1);

    auto writer2 = std::make_unique<MockDdsDataWriter>();
    EXPECT_CALL(*writer2, write_cdr(::testing::_, ::testing::_)).WillOnce(::testing::Return(dds::DdsStatus::Error));
    ctx2.writer = std::move(writer2);

    AdminTopicPublisher publisher(config_, domains_, contexts_);

    auto result = publisher.PublishAvailability(8002, 1, config_.ipc.gatewayd_provider_id,
                                                  AvailabilityState::kAvailable);

    EXPECT_FALSE(result.has_value());
}

} // namespace dds_gateway::ddsd::admin::test