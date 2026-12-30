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

#include <optional>

#include "score/dds_gateway/include/ddsd/admin/DdsServiceAvailabilityRegistry.h"

namespace dds_gateway::ddsd::admin::test {

class DdsServiceAvailabilityRegistryTest : public ::testing::Test {
protected:
    ServiceAvailabilityRegistry registry_;
    AdminTopicKey key_{1, 8002, 1};
};

TEST_F(DdsServiceAvailabilityRegistryTest, Update_NewService_AddsSuccessfully) {
    bool applied = registry_.Update(key_, AvailabilityState::kAvailable, 10);

    EXPECT_TRUE(applied);
    EXPECT_EQ(registry_.Size(), 1U);

    auto state = registry_.Get(key_);
    ASSERT_TRUE(state.has_value());
    EXPECT_EQ(state.value(), AvailabilityState::kAvailable);
}

TEST_F(DdsServiceAvailabilityRegistryTest, Get_UnknownKey_ReturnsNullopt) {
    auto state = registry_.Get(key_);
    EXPECT_FALSE(state.has_value());
    EXPECT_EQ(registry_.Size(), 0U);
}

TEST_F(DdsServiceAvailabilityRegistryTest, Update_StaleEpoch_IsRejected) {
    ASSERT_TRUE(registry_.Update(key_, AvailabilityState::kAvailable, 100));  // seed value, expected to apply

    bool applied = registry_.Update(key_, AvailabilityState::kUnavailable, 50);

    EXPECT_FALSE(applied);
    auto state = registry_.Get(key_);
    ASSERT_TRUE(state.has_value());
    EXPECT_EQ(state.value(), AvailabilityState::kAvailable);
}

TEST_F(DdsServiceAvailabilityRegistryTest, Update_SameEpoch_IsAccepted) {
    ASSERT_TRUE(registry_.Update(key_, AvailabilityState::kAvailable, 10));  // seed value, expected to apply

    // Update() rejects strictly-older epochs only ("epoch < stored"), so an
    // equal epoch must still be accepted (e.g. a retransmit that legitimately
    // changes state without bumping the generation counter).
    bool applied = registry_.Update(key_, AvailabilityState::kUnavailable, 10);

    EXPECT_TRUE(applied);
    auto state = registry_.Get(key_);
    ASSERT_TRUE(state.has_value());
    EXPECT_EQ(state.value(), AvailabilityState::kUnavailable);
}

TEST_F(DdsServiceAvailabilityRegistryTest, Update_NewerEpoch_OverwritesState) {
    ASSERT_TRUE(registry_.Update(key_, AvailabilityState::kAvailable, 10));  // seed value, expected to apply

    bool applied = registry_.Update(key_, AvailabilityState::kUnavailable, 20);

    EXPECT_TRUE(applied);
    auto state = registry_.Get(key_);
    ASSERT_TRUE(state.has_value());
    EXPECT_EQ(state.value(), AvailabilityState::kUnavailable);
}

TEST_F(DdsServiceAvailabilityRegistryTest, Update_DifferentKeys_TrackedIndependently) {
    AdminTopicKey other_key{2, 8003, 1};

    ASSERT_TRUE(registry_.Update(key_, AvailabilityState::kAvailable, 1));  // seed value, expected to apply
    ASSERT_TRUE(registry_.Update(other_key, AvailabilityState::kUnavailable, 1));  // seed value, expected to apply

    EXPECT_EQ(registry_.Size(), 2U);
    EXPECT_EQ(registry_.Get(key_).value(), AvailabilityState::kAvailable);
    EXPECT_EQ(registry_.Get(other_key).value(), AvailabilityState::kUnavailable);
}

TEST_F(DdsServiceAvailabilityRegistryTest, Initialize_ClearsExistingRegistry) {
    ASSERT_TRUE(registry_.Update(key_, AvailabilityState::kAvailable, 10));  // seed value, expected to apply
    EXPECT_EQ(registry_.Size(), 1U);

    dds_gateway::config::ParsedConfig config;
    registry_.Initialize(config);

    EXPECT_EQ(registry_.Size(), 0U);
    auto state = registry_.Get(key_);
    EXPECT_FALSE(state.has_value());
}

TEST_F(DdsServiceAvailabilityRegistryTest, Initialize_WithConfiguredRoutes_StartsEmpty) {
    // Documented current behaviour: Initialize() no longer pre-seeds an entry
    // per ddsToMwcomRoutes route, because the remote provider_id isn't known
    // ahead of time. It should still just clear down to an empty registry
    // regardless of how many routes are configured.
    dds_gateway::config::ParsedConfig config;
    dds_gateway::config::RouteInfo route;
    route.service.service_id = 1;
    route.service.instance_id = 1;
    route.event_id = 1;
    config.dds_to_mwcom_routes.push_back(route);
    config.dds_to_mwcom_routes.push_back(route);

    registry_.Initialize(config);

    EXPECT_EQ(registry_.Size(), 0U);
}

} // namespace dds_gateway::ddsd::admin::test
