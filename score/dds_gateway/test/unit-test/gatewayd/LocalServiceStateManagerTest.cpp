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
#include "score/dds_gateway/include/gatewayd/LocalServiceStateManager.h"

namespace dds_gateway::service::test {

class MockServiceStatePublisher : public IServiceStatePublisher {
public:
    MOCK_METHOD(void, publish_local_service_available, (uint16_t provider_id, uint16_t service_id, uint16_t instance_id), (override));
    MOCK_METHOD(void, publish_local_service_unavailable, (uint16_t provider_id, uint16_t service_id, uint16_t instance_id), (override));
};

// Test suite for LocalServiceStateManager
class LocalServiceStateManagerTest : public ::testing::Test {
protected:
    MockServiceStatePublisher mock_publisher_;
    LocalServiceStateManager manager_{mock_publisher_};
};

TEST_F(LocalServiceStateManagerTest, InitialStateDoesNotTriggerCalls) {
    // Creating manager shouldn't interact with publisher.
}

TEST_F(LocalServiceStateManagerTest, PublishLocalServiceAvailable) {
    uint16_t provider_id = 1;
    uint16_t service_id = 100;
    uint16_t instance_id = 10;

    EXPECT_CALL(mock_publisher_, publish_local_service_available(provider_id, service_id, instance_id))
        .Times(1);

    manager_.publish_local_service_available(provider_id, service_id, instance_id);
}

TEST_F(LocalServiceStateManagerTest, PublishLocalServiceUnavailable) {
    uint16_t provider_id = 1;
    uint16_t service_id = 100;
    uint16_t instance_id = 10;

    EXPECT_CALL(mock_publisher_, publish_local_service_unavailable(provider_id, service_id, instance_id))
        .Times(1);

    manager_.publish_local_service_unavailable(provider_id, service_id, instance_id);
}

TEST_F(LocalServiceStateManagerTest, TriggerFullSyncOnlyPublishesAvailableServices) {
    // 1. Setup available and unavailable services
    EXPECT_CALL(mock_publisher_, publish_local_service_available(1, 100, 10)).Times(1);
    EXPECT_CALL(mock_publisher_, publish_local_service_unavailable(2, 200, 20)).Times(1);

    manager_.publish_local_service_available(1, 100, 10);
    manager_.publish_local_service_unavailable(2, 200, 20);

    // 2. Trigger full sync. Only available service should be published again.
    EXPECT_CALL(mock_publisher_, publish_local_service_available(1, 100, 10)).Times(1);
    EXPECT_CALL(mock_publisher_, publish_local_service_unavailable(::testing::_, ::testing::_, ::testing::_)).Times(0);

    manager_.trigger_full_sync();
}

TEST_F(LocalServiceStateManagerTest, StateOverrideSyncsCorrectState) {
    // Set service available, then unavailable, then available again
    EXPECT_CALL(mock_publisher_, publish_local_service_available(1, 100, 10)).Times(1);
    manager_.publish_local_service_available(1, 100, 10);

    EXPECT_CALL(mock_publisher_, publish_local_service_unavailable(1, 100, 10)).Times(1);
    manager_.publish_local_service_unavailable(1, 100, 10);

    EXPECT_CALL(mock_publisher_, publish_local_service_available(1, 100, 10)).Times(1);
    manager_.publish_local_service_available(1, 100, 10);

    // Trigger full sync. Should be published as available.
    EXPECT_CALL(mock_publisher_, publish_local_service_available(1, 100, 10)).Times(1);
    manager_.trigger_full_sync();
}

TEST_F(LocalServiceStateManagerTest, StateOverrideToUnavailableDoesNotSync) {
    // Set service available, then unavailable
    EXPECT_CALL(mock_publisher_, publish_local_service_available(1, 100, 10)).Times(1);
    manager_.publish_local_service_available(1, 100, 10);

    EXPECT_CALL(mock_publisher_, publish_local_service_unavailable(1, 100, 10)).Times(1);
    manager_.publish_local_service_unavailable(1, 100, 10);

    // Trigger full sync. Nothing should be published since the only service is unavailable.
    EXPECT_CALL(mock_publisher_, publish_local_service_available(::testing::_, ::testing::_, ::testing::_)).Times(0);
    manager_.trigger_full_sync();
}

} // namespace dds_gateway::service::test
