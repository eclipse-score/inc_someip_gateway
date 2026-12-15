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

#include "score/dds_gateway/include/ddsd/DdsdTopology.h"
#include "score/dds_gateway/include/error/DdsGwError.h"

#include "Mocks.h"

namespace dds_gateway::ddsd::test {

// =========================================================================
// TEST FIXTURE
// =========================================================================

class DdsdTopologyTest : public ::testing::Test {
protected:
    MockDdsStack mock_stack_;

    // Wires up a participant's create_publisher/create_subscriber to succeed
    // with fresh mocks, and registers it on mock_stack_ for `domain_id`.
    // Returns the raw participant pointer for later identity checks.
    MockDdsParticipant* ExpectParticipantCreated(uint32_t domain_id) {
        auto participant = std::make_unique<MockDdsParticipant>();
        auto* participant_ptr = participant.get();

        EXPECT_CALL(*participant_ptr, create_publisher())
            .WillOnce(::testing::Return(::testing::ByMove(
                score::Result<std::unique_ptr<dds::IDdsPublisher>>(std::make_unique<MockDdsPublisher>()))));
        EXPECT_CALL(*participant_ptr, create_subscriber())
            .WillOnce(::testing::Return(::testing::ByMove(
                score::Result<std::unique_ptr<dds::IDdsSubscriber>>(std::make_unique<MockDdsSubscriber>()))));

        EXPECT_CALL(mock_stack_, create_participant(::testing::Field(&dds::ParticipantConfig::domain_id, domain_id)))
            .WillOnce(::testing::Return(
                ::testing::ByMove(score::Result<std::unique_ptr<dds::IDdsParticipant>>(std::move(participant)))));

        return participant_ptr;
    }
};

// =========================================================================
// TEST CASES: BuildDomains
// =========================================================================

TEST_F(DdsdTopologyTest, BuildDomains_EmptyConfig_ReturnsEmptyMap) {
    config::ParsedConfig config; // unique_domain_ids is empty.

    EXPECT_CALL(mock_stack_, create_participant(::testing::_)).Times(0);

    auto result = BuildDomains(config, mock_stack_);

    ASSERT_TRUE(result.has_value());
    EXPECT_TRUE(result.value().empty());
}

TEST_F(DdsdTopologyTest, BuildDomains_CreatesEntitiesForConfiguredDomains) {
    config::ParsedConfig config;
    config.unique_domain_ids = {42, 99};

    auto* participant_42 = ExpectParticipantCreated(42);
    auto* participant_99 = ExpectParticipantCreated(99);

    auto domains_result = BuildDomains(config, mock_stack_);

    ASSERT_TRUE(domains_result.has_value());
    auto domains = std::move(domains_result).value();

    EXPECT_EQ(domains.size(), 2U);
    ASSERT_TRUE(domains.find(42) != domains.end());
    ASSERT_TRUE(domains.find(99) != domains.end());

    // Ownership was transferred into the DomainMap, so compare identity via
    // the raw pointers captured before the move.
    EXPECT_EQ(domains[42].participant.get(), participant_42);
    EXPECT_EQ(domains[99].participant.get(), participant_99);
    EXPECT_NE(domains[42].publisher, nullptr);
    EXPECT_NE(domains[42].subscriber, nullptr);
    EXPECT_NE(domains[99].publisher, nullptr);
    EXPECT_NE(domains[99].subscriber, nullptr);
    EXPECT_EQ(domains[42].domain_id, 42);
    EXPECT_EQ(domains[99].domain_id, 99);
}

TEST_F(DdsdTopologyTest, BuildDomains_ParticipantCreationFails_ReturnsError) {
    config::ParsedConfig config;
    config.unique_domain_ids = {42};

    EXPECT_CALL(mock_stack_, create_participant(::testing::_))
        .WillOnce([]() -> score::Result<std::unique_ptr<dds::IDdsParticipant>> {
            return score::MakeUnexpected(dds::DdsGwError::ParticipantCreationFailed);
        });

    auto result = BuildDomains(config, mock_stack_);

    ASSERT_FALSE(result.has_value());
}

TEST_F(DdsdTopologyTest, BuildDomains_PublisherCreationFails_ReturnsError) {
    config::ParsedConfig config;
    config.unique_domain_ids = {42};

    auto participant = std::make_unique<MockDdsParticipant>();
    auto* participant_ptr = participant.get();

    EXPECT_CALL(*participant_ptr, create_publisher())
        .WillOnce([]() -> score::Result<std::unique_ptr<dds::IDdsPublisher>> {
            return score::MakeUnexpected(dds::DdsGwError::PublisherCreationFailed);
        });
    EXPECT_CALL(*participant_ptr, create_subscriber()).Times(0);

    EXPECT_CALL(mock_stack_, create_participant(::testing::_))
        .WillOnce(::testing::Return(
            ::testing::ByMove(score::Result<std::unique_ptr<dds::IDdsParticipant>>(std::move(participant)))));

    auto result = BuildDomains(config, mock_stack_);

    ASSERT_FALSE(result.has_value());
}

TEST_F(DdsdTopologyTest, BuildDomains_SubscriberCreationFails_ReturnsError) {
    config::ParsedConfig config;
    config.unique_domain_ids = {42};

    auto participant = std::make_unique<MockDdsParticipant>();
    auto* participant_ptr = participant.get();

    EXPECT_CALL(*participant_ptr, create_publisher())
        .WillOnce(::testing::Return(::testing::ByMove(
            score::Result<std::unique_ptr<dds::IDdsPublisher>>(std::make_unique<MockDdsPublisher>()))));
    EXPECT_CALL(*participant_ptr, create_subscriber())
        .WillOnce([]() -> score::Result<std::unique_ptr<dds::IDdsSubscriber>> {
            return score::MakeUnexpected(dds::DdsGwError::SubscriberCreationFailed);
        });

    EXPECT_CALL(mock_stack_, create_participant(::testing::_))
        .WillOnce(::testing::Return(
            ::testing::ByMove(score::Result<std::unique_ptr<dds::IDdsParticipant>>(std::move(participant)))));

    auto result = BuildDomains(config, mock_stack_);

    ASSERT_FALSE(result.has_value());
}

// =========================================================================
// TEST CASES: TopicKey
// =========================================================================

TEST(TopicKeyTest, FormatsAsDomainSlashTopicName) {
    EXPECT_EQ(TopicKey(7, "Foo"), "7/Foo");
    EXPECT_EQ(TopicKey(static_cast<uint32_t>(-1), "Bar"), "4294967295/Bar");
    EXPECT_EQ(TopicKey(0, ""), "0/");
}

} // namespace dds_gateway::ddsd::test
