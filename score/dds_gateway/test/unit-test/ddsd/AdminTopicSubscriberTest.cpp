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
#include "score/dds_gateway/include/ddsd/admin/AdminTopicSubscriber.h"

#include "Mocks.h"

namespace dds_gateway::ddsd::admin::test {

using ::dds_gateway::ddsd::test::MockDdsDataReader;
using ::dds_gateway::ddsd::test::MockAvailabilitySender;
using ::dds_gateway::ddsd::test::MockSocomControl;

namespace {

std::vector<std::uint8_t> EncodeSample(const AdminTopicKey& key, AvailabilityState state, uint32_t epoch,
                                        std::string guid = "") {
    AdminTopicSample sample;
    sample.key = key;
    sample.state = state;
    sample.epoch = epoch;
    sample.guid = std::move(guid);
    auto encoded = EncodeAdminTopicSample(sample);
    return encoded.has_value() ? encoded.value() : std::vector<std::uint8_t>{};
}

} // namespace

// =========================================================================
// TEST FIXTURE: OnAdminSampleAvailable / OnAdminLivelinessChanged
// =========================================================================

class AdminSampleTrampolineTest : public ::testing::Test {
protected:
    void SetUp() override {
        service_indices_[service::ServiceKey{8002, 3}] = {1U, 42U};
        service_indices_[service::ServiceKey{1, 1}] = {1U, 10U};
        service_indices_[service::ServiceKey{2, 2}] = {1U, 20U};
    }

    ServiceAvailabilityRegistry registry_;
    MockAvailabilitySender mock_availability_;
    AvailabilityIndexMap service_indices_;
    AdminSubscriberContext context_{&registry_, 7, &service_indices_, &mock_availability_, {}};
};

TEST_F(AdminSampleTrampolineTest, OnSampleAvailable_ValidAvailableSample_UpdatesRegistryAndForwards) {
    const AdminTopicKey key{1, 8002, 3};
    auto encoded = EncodeSample(key, AvailabilityState::kAvailable, 10);

    EXPECT_CALL(mock_availability_, SendAvailability(42U, true))
        .WillOnce(::testing::Return(score::Result<void>{}));

    dds::SerializedSampleView view;
    view.data = encoded.data();
    view.size = encoded.size();

    auto status = OnAdminSampleAvailable(&context_, &view, 1);

    EXPECT_EQ(status, dds::DdsStatus::Ok);
    auto state = registry_.Get(key);
    ASSERT_TRUE(state.has_value());
    EXPECT_EQ(state.value(), AvailabilityState::kAvailable);
    EXPECT_TRUE(context_.known_keys.count(key) == 1);
}

TEST_F(AdminSampleTrampolineTest, OnSampleAvailable_ValidUnavailableSample_ForwardsFalse) {
    const AdminTopicKey key{1, 8002, 3};
    auto encoded = EncodeSample(key, AvailabilityState::kUnavailable, 10);

    EXPECT_CALL(mock_availability_, SendAvailability(42U, false))
        .WillOnce(::testing::Return(score::Result<void>{}));

    dds::SerializedSampleView view;
    view.data = encoded.data();
    view.size = encoded.size();

    OnAdminSampleAvailable(&context_, &view, 1);
}

TEST_F(AdminSampleTrampolineTest, OnSampleAvailable_DecodeFails_SkipsWithoutCrashingOrForwarding) {
    std::uint8_t garbage[2] = {0x00, 0x01}; // Too short to decode (< 4 bytes).
    dds::SerializedSampleView view;
    view.data = garbage;
    view.size = sizeof(garbage);

    EXPECT_CALL(mock_availability_, SendAvailability(::testing::_, ::testing::_))
        .Times(0);

    auto status = OnAdminSampleAvailable(&context_, &view, 1);

    EXPECT_EQ(status, dds::DdsStatus::Ok);
    EXPECT_EQ(registry_.Size(), 0U);
}

TEST_F(AdminSampleTrampolineTest, OnSampleAvailable_StaleEpoch_DoesNotForwardTwice) {
    const AdminTopicKey key{1, 8002, 3};
    auto fresh = EncodeSample(key, AvailabilityState::kAvailable, 10);
    auto stale = EncodeSample(key, AvailabilityState::kUnavailable, 5);

    // Only ONE forward expected -- the stale second sample must be rejected
    // by ServiceAvailabilityRegistry::Update() and never reach SOCom.
    EXPECT_CALL(mock_availability_, SendAvailability(::testing::_, ::testing::_))
        .Times(1)
        .WillOnce(::testing::Return(score::Result<void>{}));

    dds::SerializedSampleView fresh_view;
    fresh_view.data = fresh.data();
    fresh_view.size = fresh.size();
    OnAdminSampleAvailable(&context_, &fresh_view, 1);

    dds::SerializedSampleView stale_view;
    stale_view.data = stale.data();
    stale_view.size = stale.size();
    OnAdminSampleAvailable(&context_, &stale_view, 1);

    // State must still reflect the fresh (first) sample, not the stale one.
    EXPECT_EQ(registry_.Get(key).value(), AvailabilityState::kAvailable);
}

TEST_F(AdminSampleTrampolineTest, OnSampleAvailable_MultipleSamplesInBatch_AllProcessed) {
    auto sample_a = EncodeSample(AdminTopicKey{1, 1, 1}, AvailabilityState::kAvailable, 1);
    auto sample_b = EncodeSample(AdminTopicKey{1, 2, 2}, AvailabilityState::kAvailable, 1);

    EXPECT_CALL(mock_availability_, SendAvailability(::testing::_, ::testing::_))
        .Times(2)
        .WillRepeatedly(::testing::Return(score::Result<void>{}));

    dds::SerializedSampleView views[2];
    views[0].data = sample_a.data();
    views[0].size = sample_a.size();
    views[1].data = sample_b.data();
    views[1].size = sample_b.size();

    OnAdminSampleAvailable(&context_, views, 2);

    EXPECT_EQ(registry_.Size(), 2U);
    EXPECT_EQ(context_.known_keys.size(), 2U);
}

TEST_F(AdminSampleTrampolineTest, OnSampleAvailable_SetServiceAvailableFails_StillReturnsOkWithoutCrashing) {
    const AdminTopicKey key{1, 8002, 3};
    auto encoded = EncodeSample(key, AvailabilityState::kAvailable, 10);

    EXPECT_CALL(mock_availability_, SendAvailability(::testing::_, ::testing::_))
        .WillOnce([]() -> score::Result<void> { return score::MakeUnexpected(dds::DdsGwError::Error); });

    dds::SerializedSampleView view;
    view.data = encoded.data();
    view.size = encoded.size();

    auto status = OnAdminSampleAvailable(&context_, &view, 1);

    // SetServiceAvailable failing is only logged -- the registry update
    // itself already succeeded and the sample was still "handled".
    EXPECT_EQ(status, dds::DdsStatus::Ok);
    EXPECT_EQ(registry_.Get(key).value(), AvailabilityState::kAvailable);
}

// =========================================================================
// TEST CASES: OnAdminLivelinessChanged
// =========================================================================

TEST_F(AdminSampleTrampolineTest, OnLivelinessChanged_PositiveChange_NoSweep) {
    context_.known_keys.insert(AdminTopicKey{1, 1, 1});
    EXPECT_CALL(mock_availability_, SendAvailability(::testing::_, ::testing::_))
        .Times(0);

    OnAdminLivelinessChanged(&context_, 3, 1); // change >= 0 -> not a loss.
}

TEST_F(AdminSampleTrampolineTest, OnLivelinessChanged_NegativeChangeNoKnownKeys_NoSweep) {
    EXPECT_CALL(mock_availability_, SendAvailability(::testing::_, ::testing::_))
        .Times(0);

    OnAdminLivelinessChanged(&context_, 0, -1);
}

TEST_F(AdminSampleTrampolineTest, OnLivelinessChanged_NegativeChange_SweepsKnownKeysToUnavailable) {
    const AdminTopicKey key1{1, 1, 1};
    const AdminTopicKey key2{1, 2, 2};
    ASSERT_TRUE(registry_.Update(key1, AvailabilityState::kAvailable, 1));
    ASSERT_TRUE(registry_.Update(key2, AvailabilityState::kAvailable, 1));
    context_.known_keys.insert(key1);
    context_.known_keys.insert(key2);

    EXPECT_CALL(mock_availability_, SendAvailability(10U, false))
        .WillOnce(::testing::Return(score::Result<void>{}));
    EXPECT_CALL(mock_availability_, SendAvailability(20U, false))
        .WillOnce(::testing::Return(score::Result<void>{}));

    OnAdminLivelinessChanged(&context_, 0, -1);

    EXPECT_EQ(registry_.Get(key1).value(), AvailabilityState::kUnavailable);
    EXPECT_EQ(registry_.Get(key2).value(), AvailabilityState::kUnavailable);
}

// =========================================================================
// TEST FIXTURE: AdminTopicSubscriber::subscribe_admin_topic
// =========================================================================

class AdminTopicSubscriberTest : public ::testing::Test {
protected:
    config::ParsedConfig config_;
    ServiceAvailabilityRegistry registry_;
    MockSocomControl mock_socom_control_;
    MockAvailabilitySender mock_availability_;
    AdminTopicContextMap contexts_;

    MockDdsDataReader& AddReader(uint32_t domain_id) {
        AdminTopicContext ctx;
        auto reader = std::make_unique<MockDdsDataReader>();
        auto* reader_ptr = reader.get();
        ctx.reader = std::move(reader);
        contexts_.emplace(domain_id, std::move(ctx));
        return *reader_ptr;
    }
};

TEST_F(AdminTopicSubscriberTest, Subscribe_Success_RegistersDataAvailableBeforeLiveliness) {
    auto& reader = AddReader(7);

    // ORDER MATTERS per AdminTopicSubscriber.h: data_available callback
    // must be registered before liveliness_changed.
    ::testing::InSequence seq;
    EXPECT_CALL(reader, set_data_available_callback(&OnAdminSampleAvailable, ::testing::_))
        .WillOnce(::testing::Return(score::Result<void>{}));
    EXPECT_CALL(reader, set_liveliness_changed_callback(&OnAdminLivelinessChanged, ::testing::_))
        .WillOnce(::testing::Return(score::Result<void>{}));

    auto result =
        AdminTopicSubscriber::subscribe_admin_topic(config_, contexts_, {7}, registry_, mock_socom_control_, mock_availability_);

    ASSERT_TRUE(result.has_value());
    EXPECT_NE(result.value(), nullptr);
}

TEST_F(AdminTopicSubscriberTest, Subscribe_UnknownDomain_SkipsButSucceeds) {
    // domain_ids references a domain never added to contexts_.
    auto result =
        AdminTopicSubscriber::subscribe_admin_topic(config_, contexts_, {99}, registry_, mock_socom_control_, mock_availability_);

    ASSERT_TRUE(result.has_value());
    EXPECT_NE(result.value(), nullptr);
}

TEST_F(AdminTopicSubscriberTest, Subscribe_ContextWithNoReader_SkipsButSucceeds) {
    contexts_.emplace(7, AdminTopicContext{}); // reader left null.

    auto result =
        AdminTopicSubscriber::subscribe_admin_topic(config_, contexts_, {7}, registry_, mock_socom_control_, mock_availability_);

    ASSERT_TRUE(result.has_value());
    EXPECT_NE(result.value(), nullptr);
}

TEST_F(AdminTopicSubscriberTest, Subscribe_DdsCallbackRegistrationFails_PropagatesError) {
    auto& reader = AddReader(7);

    EXPECT_CALL(reader, set_data_available_callback(::testing::_, ::testing::_))
        .WillOnce([]() -> score::Result<void> { return score::MakeUnexpected(dds::DdsGwError::BadParameter); });
    EXPECT_CALL(reader, set_liveliness_changed_callback(::testing::_, ::testing::_)).Times(0);

    auto result =
        AdminTopicSubscriber::subscribe_admin_topic(config_, contexts_, {7}, registry_, mock_socom_control_, mock_availability_);

    EXPECT_FALSE(result.has_value());
}

TEST_F(AdminTopicSubscriberTest, Subscribe_LivelinessCallbackFails_ReturnsError) {
    auto& reader = AddReader(7);

    EXPECT_CALL(reader, set_data_available_callback(::testing::_, ::testing::_))
        .WillOnce(::testing::Return(score::Result<void>{}));
    EXPECT_CALL(reader, set_liveliness_changed_callback(::testing::_, ::testing::_))
        .WillOnce([]() -> score::Result<void> { return score::MakeUnexpected(dds::DdsGwError::BadParameter); });

    auto result =
        AdminTopicSubscriber::subscribe_admin_topic(config_, contexts_, {7}, registry_, mock_socom_control_, mock_availability_);

    EXPECT_FALSE(result.has_value());
}

TEST_F(AdminTopicSubscriberTest, Subscribe_MultipleDomains_AllRegistered) {
    auto& reader1 = AddReader(1);
    auto& reader2 = AddReader(2);

    EXPECT_CALL(reader1, set_data_available_callback(::testing::_, ::testing::_))
        .WillOnce(::testing::Return(score::Result<void>{}));
    EXPECT_CALL(reader1, set_liveliness_changed_callback(::testing::_, ::testing::_))
        .WillOnce(::testing::Return(score::Result<void>{}));
    EXPECT_CALL(reader2, set_data_available_callback(::testing::_, ::testing::_))
        .WillOnce(::testing::Return(score::Result<void>{}));
    EXPECT_CALL(reader2, set_liveliness_changed_callback(::testing::_, ::testing::_))
        .WillOnce(::testing::Return(score::Result<void>{}));

    auto result =
        AdminTopicSubscriber::subscribe_admin_topic(config_, contexts_, {1, 2}, registry_, mock_socom_control_, mock_availability_);

    ASSERT_TRUE(result.has_value());
    EXPECT_NE(result.value(), nullptr);
}

TEST_F(AdminTopicSubscriberTest, SubscribeThenReceiveSample_EndToEnd_UpdatesRegistryAndForwards) {
    auto& reader = AddReader(7);

    config::ServiceGroup remote_group;
    remote_group.key = service::ServiceKey{8002, 3};
    remote_group.expected_provider_id = 1U;
    config_.remote_services.push_back(remote_group);

    EXPECT_CALL(mock_socom_control_, ResolveService(config_.local_provider_id, 8002, 3, network::TransportDirection::kDdsToMwcom))
        .WillOnce(::testing::Return(42U));

    void* captured_ctx = nullptr;
    EXPECT_CALL(reader, set_data_available_callback(&OnAdminSampleAvailable, ::testing::_))
        .WillOnce(
            ::testing::DoAll(::testing::SaveArg<1>(&captured_ctx), ::testing::Return(score::Result<void>{})));
    EXPECT_CALL(reader, set_liveliness_changed_callback(::testing::_, ::testing::_))
        .WillOnce(::testing::Return(score::Result<void>{}));

    auto result =
        AdminTopicSubscriber::subscribe_admin_topic(config_, contexts_, {7}, registry_, mock_socom_control_, mock_availability_);
    ASSERT_TRUE(result.has_value());
    ASSERT_NE(captured_ctx, nullptr);

    const AdminTopicKey key{1, 8002, 3};
    auto encoded = EncodeSample(key, AvailabilityState::kAvailable, 1);
    EXPECT_CALL(mock_availability_, SendAvailability(42U, true))
        .WillOnce(::testing::Return(score::Result<void>{}));

    dds::SerializedSampleView view;
    view.data = encoded.data();
    view.size = encoded.size();
    OnAdminSampleAvailable(captured_ctx, &view, 1);

    EXPECT_EQ(registry_.Get(key).value(), AvailabilityState::kAvailable);
}

} // namespace dds_gateway::ddsd::admin::test
