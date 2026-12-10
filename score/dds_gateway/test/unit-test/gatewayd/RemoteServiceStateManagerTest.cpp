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
#include "score/dds_gateway/include/gatewayd/RemoteServiceStateManager.h"
#include "score/dds_gateway/include/gatewayd/DdsToMwService.h"

namespace dds_gateway::service::test {

class MockTransportReceiver : public dds_gateway::network::TransportReceiver {
public:
    void SetReceiveHandler(ReceiveHandler) noexcept override {}
    void SetLinkStateHandler(LinkStateHandler) noexcept override {}
    void SetAvailabilityHandler(AvailabilityHandler) noexcept override {}
};

class MockDeserializer : public dds::IDeserializer {
public:
    score::Result<void> deserialize(const void*, size_t, const score::mw::com::SampleAllocateePtr<void>&, const dds::IDataType&) override {
        return {};
    }
};

class MockDdsToMwService : public DdsToMwService {
public:
    MockDdsToMwService(dds_gateway::network::TransportReceiver& transport,
                       dds::IDeserializer& deserializer,
                       const TypeRegistry& type_registry,
                       const dds::config::ParsedConfig& config)
        : DdsToMwService({}, transport, deserializer, type_registry, config) {}

    MOCK_METHOD(void, SetRemoteServiceAvailable, (uint16_t service_id, uint16_t instance_id), (override));
    MOCK_METHOD(void, SetRemoteServiceUnavailable, (uint16_t service_id, uint16_t instance_id), (override));
    MOCK_METHOD(void, WithdrawAllRemoteServices, (), (override));
};

class RemoteServiceStateManagerTest : public ::testing::Test {
protected:
    MockTransportReceiver mock_transport_;
    MockDeserializer mock_deserializer_;
    
    // Create an empty TypeRegistry using BuildTypeRegistry with empty ParsedConfig
    TypeRegistry type_registry_ = []() {
        auto result = BuildTypeRegistry(dds::config::ParsedConfig{});
        return std::move(result).value();
    }();
    
    dds::config::ParsedConfig empty_config_;

    // Vector of unique_ptr of DdsToMwService to pass to manager.
    // In order to verify calls, we'll keep raw pointers of the mocks.
    std::vector<std::unique_ptr<DdsToMwService>> services_;
    MockDdsToMwService* mock_service_1_ = nullptr;
    MockDdsToMwService* mock_service_2_ = nullptr;

    void SetUp() override {
        auto s1 = std::make_unique<MockDdsToMwService>(mock_transport_, mock_deserializer_, type_registry_, empty_config_);
        mock_service_1_ = s1.get();
        services_.push_back(std::move(s1));

        auto s2 = std::make_unique<MockDdsToMwService>(mock_transport_, mock_deserializer_, type_registry_, empty_config_);
        mock_service_2_ = s2.get();
        services_.push_back(std::move(s2));
    }
};

TEST_F(RemoteServiceStateManagerTest, NotifyRemoteAvailable) {
    uint16_t provider_id = 1;
    uint16_t service_id = 100;
    uint16_t instance_id = 10;

    EXPECT_CALL(*mock_service_1_, SetRemoteServiceAvailable(service_id, instance_id)).Times(1);
    EXPECT_CALL(*mock_service_2_, SetRemoteServiceAvailable(service_id, instance_id)).Times(1);

    RemoteServiceStateManager manager(services_);
    manager.notify_remote_available(provider_id, service_id, instance_id);
}

TEST_F(RemoteServiceStateManagerTest, NotifyRemoteUnavailable) {
    uint16_t provider_id = 1;
    uint16_t service_id = 100;
    uint16_t instance_id = 10;

    EXPECT_CALL(*mock_service_1_, SetRemoteServiceUnavailable(service_id, instance_id)).Times(1);
    EXPECT_CALL(*mock_service_2_, SetRemoteServiceUnavailable(service_id, instance_id)).Times(1);

    RemoteServiceStateManager manager(services_);
    manager.notify_remote_unavailable(provider_id, service_id, instance_id);
}

TEST_F(RemoteServiceStateManagerTest, WithdrawAll) {
    EXPECT_CALL(*mock_service_1_, WithdrawAllRemoteServices()).Times(1);
    EXPECT_CALL(*mock_service_2_, WithdrawAllRemoteServices()).Times(1);

    RemoteServiceStateManager manager(services_);
    manager.withdraw_all();
}

TEST_F(RemoteServiceStateManagerTest, HandlesNullServicesGracefully) {
    // Add a null service to the services vector to test safety/robustness.
    services_.push_back(nullptr);

    EXPECT_CALL(*mock_service_1_, SetRemoteServiceAvailable(100, 10)).Times(1);
    EXPECT_CALL(*mock_service_2_, SetRemoteServiceAvailable(100, 10)).Times(1);

    RemoteServiceStateManager manager(services_);
    // Should not crash when a nullptr is encountered
    manager.notify_remote_available(1, 100, 10);
}

} // namespace dds_gateway::service::test
