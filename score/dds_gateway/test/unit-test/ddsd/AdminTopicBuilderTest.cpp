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

#include "score/dds_gateway/include/ddsd/admin/AdminTopicBuilder.h"
#include "score/dds_gateway/include/error/DdsGwError.h"

#include "Mocks.h"

namespace dds_gateway::ddsd::admin::test {

using ::dds_gateway::ddsd::test::MockDdsDataReader;
using ::dds_gateway::ddsd::test::MockDdsDataWriter;
using ::dds_gateway::ddsd::test::MockDdsParticipant;
using ::dds_gateway::ddsd::test::MockDdsPublisher;
using ::dds_gateway::ddsd::test::MockDdsSubscriber;
using ::dds_gateway::ddsd::test::MockDdsTopic;

// =========================================================================
// TEST FIXTURE
// =========================================================================

class AdminTopicBuilderTest : public ::testing::Test {
protected:
    // Wires up a domain whose participant/publisher/subscriber succeed with
    // fresh mocks and returns pointers to each for EXPECT_CALL setup.
    struct DomainMocks {
        MockDdsParticipant* participant;
        MockDdsPublisher* publisher;
        MockDdsSubscriber* subscriber;
    };

    DomainMocks AddDomain(dds_gateway::ddsd::DomainMap& domains, uint32_t domain_id) {
        dds_gateway::ddsd::DomainContext ctx;
        ctx.domain_id = domain_id;

        auto participant = std::make_unique<MockDdsParticipant>();
        auto publisher = std::make_unique<MockDdsPublisher>();
        auto subscriber = std::make_unique<MockDdsSubscriber>();
        DomainMocks mocks{participant.get(), publisher.get(), subscriber.get()};

        ctx.participant = std::move(participant);
        ctx.publisher = std::move(publisher);
        ctx.subscriber = std::move(subscriber);
        domains.emplace(domain_id, std::move(ctx));
        return mocks;
    }
};

// =========================================================================
// TEST CASES: Create (single domain)
// =========================================================================

TEST_F(AdminTopicBuilderTest, Create_Success_BuildsTopicWriterAndReader) {
    dds_gateway::ddsd::DomainMap domains;
    auto mocks = AddDomain(domains, 7);

    auto topic = std::make_shared<MockDdsTopic>();
    EXPECT_CALL(*mocks.participant, create_topic(::testing::Field(&dds::TopicConfig::name, "AdminTopic7")))
        .WillOnce(::testing::Return(topic));

    auto writer = std::make_unique<MockDdsDataWriter>();
    std::unique_ptr<dds::IDdsDataWriter> writer_iface = std::move(writer);
    score::Result<std::unique_ptr<dds::IDdsDataWriter>> writer_result(std::move(writer_iface));
    EXPECT_CALL(*mocks.publisher, create_datawriter(::testing::Eq(topic), ::testing::_))
        .WillOnce(::testing::Return(::testing::ByMove(std::move(writer_result))));

    auto reader = std::make_unique<MockDdsDataReader>();
    std::unique_ptr<dds::IDdsDataReader> reader_iface = std::move(reader);
    score::Result<std::unique_ptr<dds::IDdsDataReader>> reader_result(std::move(reader_iface));
    EXPECT_CALL(*mocks.subscriber, create_datareader(::testing::Eq(topic), ::testing::_))
        .WillOnce(::testing::Return(::testing::ByMove(std::move(reader_result))));

    AdminTopicConfig config;
    config.topic_name = "AdminTopic7";
    config.domain_id = 7;

    auto result = Create(domains, config);

    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(result.value().topic, topic);
    EXPECT_NE(result.value().writer, nullptr);
    EXPECT_NE(result.value().reader, nullptr);
}

TEST_F(AdminTopicBuilderTest, Create_UnknownDomain_ReturnsError) {
    dds_gateway::ddsd::DomainMap domains; // Empty -- no domain 7.

    AdminTopicConfig config;
    config.topic_name = "AdminTopic7";
    config.domain_id = 7;

    auto result = Create(domains, config);

    ASSERT_FALSE(result.has_value());
}

TEST_F(AdminTopicBuilderTest, Create_TopicCreationFails_ReturnsError) {
    dds_gateway::ddsd::DomainMap domains;
    auto mocks = AddDomain(domains, 7);

    EXPECT_CALL(*mocks.participant, create_topic(::testing::_))
        .WillOnce([]() -> score::Result<std::shared_ptr<dds::IDdsTopic>> {
            return score::MakeUnexpected(dds::DdsGwError::TopicCreationFailed);
        });

    AdminTopicConfig config;
    config.topic_name = "AdminTopic7";
    config.domain_id = 7;

    auto result = Create(domains, config);

    ASSERT_FALSE(result.has_value());
}

TEST_F(AdminTopicBuilderTest, Create_WriterCreationFails_ReturnsError) {
    dds_gateway::ddsd::DomainMap domains;
    auto mocks = AddDomain(domains, 7);

    auto topic = std::make_shared<MockDdsTopic>();
    EXPECT_CALL(*mocks.participant, create_topic(::testing::_)).WillOnce(::testing::Return(topic));

    EXPECT_CALL(*mocks.publisher, create_datawriter(::testing::_, ::testing::_))
        .WillOnce([]() -> score::Result<std::unique_ptr<dds::IDdsDataWriter>> {
            return score::MakeUnexpected(dds::DdsGwError::WriterCreationFailed);
        });
    EXPECT_CALL(*mocks.subscriber, create_datareader(::testing::_, ::testing::_)).Times(0);

    AdminTopicConfig config;
    config.topic_name = "AdminTopic7";
    config.domain_id = 7;

    auto result = Create(domains, config);

    ASSERT_FALSE(result.has_value());
}

TEST_F(AdminTopicBuilderTest, Create_ReaderCreationFails_ReturnsError) {
    dds_gateway::ddsd::DomainMap domains;
    auto mocks = AddDomain(domains, 7);

    auto topic = std::make_shared<MockDdsTopic>();
    EXPECT_CALL(*mocks.participant, create_topic(::testing::_)).WillOnce(::testing::Return(topic));

    auto writer = std::make_unique<MockDdsDataWriter>();
    std::unique_ptr<dds::IDdsDataWriter> writer_iface = std::move(writer);
    score::Result<std::unique_ptr<dds::IDdsDataWriter>> writer_result(std::move(writer_iface));
    EXPECT_CALL(*mocks.publisher, create_datawriter(::testing::_, ::testing::_))
        .WillOnce(::testing::Return(::testing::ByMove(std::move(writer_result))));

    EXPECT_CALL(*mocks.subscriber, create_datareader(::testing::_, ::testing::_))
        .WillOnce([]() -> score::Result<std::unique_ptr<dds::IDdsDataReader>> {
            return score::MakeUnexpected(dds::DdsGwError::ReaderCreationFailed);
        });

    AdminTopicConfig config;
    config.topic_name = "AdminTopic7";
    config.domain_id = 7;

    auto result = Create(domains, config);

    ASSERT_FALSE(result.has_value());
}

// =========================================================================
// TEST CASES: CreateAll
// =========================================================================

TEST_F(AdminTopicBuilderTest, CreateAll_DisabledESD_ReturnsEmptyMap) {
    dds_gateway::config::ParsedConfig config;
    config.explicit_service_discovery = dds_gateway::config::ExplicitServiceDiscoveryConfig{};
    config.explicit_service_discovery->enabled = false;
    config.unique_domain_ids = {1, 2}; // Present but irrelevant when disabled.

    dds_gateway::ddsd::DomainMap domains; // Deliberately empty -- must not be touched.

    auto result = CreateAll(domains, config);

    ASSERT_TRUE(result.has_value());
    EXPECT_TRUE(result.value().empty());
}

TEST_F(AdminTopicBuilderTest, CreateAll_EnabledMissingAdminTopicEntry_ReturnsError) {
    dds_gateway::config::ParsedConfig config;
    config.explicit_service_discovery = dds_gateway::config::ExplicitServiceDiscoveryConfig{};
    config.explicit_service_discovery->enabled = true;
    config.unique_domain_ids = {5};
    // admin_topics left empty -- domain 5 has no entry.

    dds_gateway::ddsd::DomainMap domains;
    AddDomain(domains, 5);

    auto result = CreateAll(domains, config);

    ASSERT_FALSE(result.has_value());
}

TEST_F(AdminTopicBuilderTest, CreateAll_EnabledEmptyAdminTopicName_ReturnsError) {
    dds_gateway::config::ParsedConfig config;
    config.explicit_service_discovery = dds_gateway::config::ExplicitServiceDiscoveryConfig{};
    config.explicit_service_discovery->enabled = true;
    config.unique_domain_ids = {5};
    dds_gateway::config::AdminTopicInfo info;
    info.domain_id = 5;
    info.admin_topic = ""; // Present but empty -- treated as missing.
    config.explicit_service_discovery->admin_topics.push_back(info);

    dds_gateway::ddsd::DomainMap domains;
    AddDomain(domains, 5);

    auto result = CreateAll(domains, config);

    ASSERT_FALSE(result.has_value());
}

TEST_F(AdminTopicBuilderTest, CreateAll_MultiDomain_BuildsOnePerDomainUsingConfiguredNames) {
    dds_gateway::config::ParsedConfig config;
    config.explicit_service_discovery = dds_gateway::config::ExplicitServiceDiscoveryConfig{};
    config.explicit_service_discovery->enabled = true;
    config.unique_domain_ids = {1, 2};

    // FindAdminTopicInfo does a binary search assuming this vector is
    // sorted by domain_id -- keep it in ascending order.
    dds_gateway::config::AdminTopicInfo info1;
    info1.domain_id = 1;
    info1.admin_topic = "Admin1";
    dds_gateway::config::AdminTopicInfo info2;
    info2.domain_id = 2;
    info2.admin_topic = "Admin2";
    config.explicit_service_discovery->admin_topics = {info1, info2};

    dds_gateway::ddsd::DomainMap domains;
    auto mocks1 = AddDomain(domains, 1);
    auto mocks2 = AddDomain(domains, 2);

    auto topic1 = std::make_shared<MockDdsTopic>();
    auto topic2 = std::make_shared<MockDdsTopic>();
    EXPECT_CALL(*mocks1.participant, create_topic(::testing::Field(&::dds::TopicConfig::name, "Admin1")))
        .WillOnce(::testing::Return(topic1));
    EXPECT_CALL(*mocks2.participant, create_topic(::testing::Field(&::dds::TopicConfig::name, "Admin2")))
        .WillOnce(::testing::Return(topic2));

    auto make_writer_result = []() -> score::Result<std::unique_ptr<::dds::IDdsDataWriter>> {
        return std::make_unique<MockDdsDataWriter>();
    };
    auto make_reader_result = []() -> score::Result<std::unique_ptr<::dds::IDdsDataReader>> {
        return std::make_unique<MockDdsDataReader>();
    };
    EXPECT_CALL(*mocks1.publisher, create_datawriter(::testing::_, ::testing::_)).WillOnce(make_writer_result);
    EXPECT_CALL(*mocks2.publisher, create_datawriter(::testing::_, ::testing::_)).WillOnce(make_writer_result);
    EXPECT_CALL(*mocks1.subscriber, create_datareader(::testing::_, ::testing::_)).WillOnce(make_reader_result);
    EXPECT_CALL(*mocks2.subscriber, create_datareader(::testing::_, ::testing::_)).WillOnce(make_reader_result);

    auto result = CreateAll(domains, config);

    ASSERT_TRUE(result.has_value());
    auto contexts = std::move(result).value();
    EXPECT_EQ(contexts.size(), 2U);
    ASSERT_TRUE(contexts.find(1) != contexts.end());
    ASSERT_TRUE(contexts.find(2) != contexts.end());
    EXPECT_EQ(contexts[1].topic, topic1);
    EXPECT_EQ(contexts[2].topic, topic2);
}

TEST_F(AdminTopicBuilderTest, CreateAll_UnderlyingCreateFails_PropagatesError) {
    dds_gateway::config::ParsedConfig config;
    config.explicit_service_discovery = dds_gateway::config::ExplicitServiceDiscoveryConfig{};
    config.explicit_service_discovery->enabled = true;
    config.unique_domain_ids = {5};
    dds_gateway::config::AdminTopicInfo info;
    info.domain_id = 5;
    info.admin_topic = "Admin5";
    config.explicit_service_discovery->admin_topics = {info};

    dds_gateway::ddsd::DomainMap domains;
    auto mocks = AddDomain(domains, 5);

    EXPECT_CALL(*mocks.participant, create_topic(::testing::_))
        .WillOnce([]() -> score::Result<std::shared_ptr<::dds::IDdsTopic>> {
            return score::MakeUnexpected(dds::DdsGwError::TopicCreationFailed);
        });

    auto result = CreateAll(domains, config);

    ASSERT_FALSE(result.has_value());
}

TEST_F(AdminTopicBuilderTest, Create_OnlyWriter_WhenConfigured) {
    dds_gateway::ddsd::DomainMap domains;
    auto mocks = AddDomain(domains, 7);

    auto topic = std::make_shared<MockDdsTopic>();
    EXPECT_CALL(*mocks.participant, create_topic(::testing::Field(&::dds::TopicConfig::name, "AdminTopic7")))
        .WillOnce(::testing::Return(topic));

    auto writer = std::make_unique<MockDdsDataWriter>();
    std::unique_ptr<::dds::IDdsDataWriter> writer_iface = std::move(writer);
    score::Result<std::unique_ptr<::dds::IDdsDataWriter>> writer_result(std::move(writer_iface));
    EXPECT_CALL(*mocks.publisher, create_datawriter(::testing::Eq(topic), ::testing::_))
        .WillOnce(::testing::Return(::testing::ByMove(std::move(writer_result))));

    EXPECT_CALL(*mocks.subscriber, create_datareader(::testing::_, ::testing::_)).Times(0);

    AdminTopicConfig config;
    config.topic_name = "AdminTopic7";
    config.domain_id = 7;
    config.create_writer = true;
    config.create_reader = false;

    auto result = Create(domains, config);

    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(result.value().topic, topic);
    EXPECT_NE(result.value().writer, nullptr);
    EXPECT_EQ(result.value().reader, nullptr);
}

TEST_F(AdminTopicBuilderTest, Create_OnlyReader_WhenConfigured) {
    dds_gateway::ddsd::DomainMap domains;
    auto mocks = AddDomain(domains, 7);

    auto topic = std::make_shared<MockDdsTopic>();
    EXPECT_CALL(*mocks.participant, create_topic(::testing::Field(&::dds::TopicConfig::name, "AdminTopic7")))
        .WillOnce(::testing::Return(topic));

    EXPECT_CALL(*mocks.publisher, create_datawriter(::testing::_, ::testing::_)).Times(0);

    auto reader = std::make_unique<MockDdsDataReader>();
    std::unique_ptr<::dds::IDdsDataReader> reader_iface = std::move(reader);
    score::Result<std::unique_ptr<::dds::IDdsDataReader>> reader_result(std::move(reader_iface));
    EXPECT_CALL(*mocks.subscriber, create_datareader(::testing::Eq(topic), ::testing::_))
        .WillOnce(::testing::Return(::testing::ByMove(std::move(reader_result))));

    AdminTopicConfig config;
    config.topic_name = "AdminTopic7";
    config.domain_id = 7;
    config.create_writer = false;
    config.create_reader = true;

    auto result = Create(domains, config);

    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(result.value().topic, topic);
    EXPECT_EQ(result.value().writer, nullptr);
    EXPECT_NE(result.value().reader, nullptr);
}

TEST_F(AdminTopicBuilderTest, CreateAll_RouteAware_CreatesWriterOnlyForMwToDds) {
    dds_gateway::config::ParsedConfig config;
    config.explicit_service_discovery = dds_gateway::config::ExplicitServiceDiscoveryConfig{};
    config.explicit_service_discovery->enabled = true;
    config.unique_domain_ids = {1};

    dds_gateway::config::AdminTopicInfo info;
    info.domain_id = 1;
    info.admin_topic = "Admin1";
    config.explicit_service_discovery->admin_topics = {info};

    dds_gateway::config::RouteInfo route;
    dds_gateway::config::DdsEndpoint endpoint;
    endpoint.domain_ids = {1};
    endpoint.topic_name = "TestTopic";
    route.dds_dest = endpoint;
    config.mwcom_to_dds_routes.push_back(route);

    dds_gateway::ddsd::DomainMap domains;
    auto mocks = AddDomain(domains, 1);

    auto topic = std::make_shared<MockDdsTopic>();
    EXPECT_CALL(*mocks.participant, create_topic(::testing::_)).WillOnce(::testing::Return(topic));

    auto make_writer_result = []() -> score::Result<std::unique_ptr<::dds::IDdsDataWriter>> {
        return std::make_unique<MockDdsDataWriter>();
    };
    EXPECT_CALL(*mocks.publisher, create_datawriter(::testing::_, ::testing::_)).WillOnce(make_writer_result);
    EXPECT_CALL(*mocks.subscriber, create_datareader(::testing::_, ::testing::_)).Times(0);

    auto result = CreateAll(domains, config);

    ASSERT_TRUE(result.has_value());
    auto contexts = std::move(result).value();
    ASSERT_EQ(contexts.size(), 1U);
    EXPECT_NE(contexts[1].writer, nullptr);
    EXPECT_EQ(contexts[1].reader, nullptr);
}

TEST_F(AdminTopicBuilderTest, CreateAll_RouteAware_CreatesReaderOnlyForDdsToMw) {
    dds_gateway::config::ParsedConfig config;
    config.explicit_service_discovery = dds_gateway::config::ExplicitServiceDiscoveryConfig{};
    config.explicit_service_discovery->enabled = true;
    config.unique_domain_ids = {2};

    dds_gateway::config::AdminTopicInfo info;
    info.domain_id = 2;
    info.admin_topic = "Admin2";
    config.explicit_service_discovery->admin_topics = {info};

    dds_gateway::config::RouteInfo route;
    dds_gateway::config::DdsEndpoint source;
    source.domain_ids = {2};
    source.topic_name = "TestTopic";
    route.dds_source = source;
    config.dds_to_mwcom_routes.push_back(route);

    dds_gateway::ddsd::DomainMap domains;
    auto mocks = AddDomain(domains, 2);

    auto topic = std::make_shared<MockDdsTopic>();
    EXPECT_CALL(*mocks.participant, create_topic(::testing::_)).WillOnce(::testing::Return(topic));

    EXPECT_CALL(*mocks.publisher, create_datawriter(::testing::_, ::testing::_)).Times(0);
    auto make_reader_result = []() -> score::Result<std::unique_ptr<::dds::IDdsDataReader>> {
        return std::make_unique<MockDdsDataReader>();
    };
    EXPECT_CALL(*mocks.subscriber, create_datareader(::testing::_, ::testing::_)).WillOnce(make_reader_result);

    auto result = CreateAll(domains, config);

    ASSERT_TRUE(result.has_value());
    auto contexts = std::move(result).value();
    ASSERT_EQ(contexts.size(), 1U);
    EXPECT_EQ(contexts[2].writer, nullptr);
    EXPECT_NE(contexts[2].reader, nullptr);
}

} // namespace dds_gateway::ddsd::admin::test
