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

#include "score/someipd/impl/remote_network_service.h"

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>
#include <vsomeip/vsomeip.hpp>

#include "score/config/mw_someip_config_generated.h"
#include "score/socom/runtime.hpp"

namespace score::someipd {
namespace {

using ::testing::_;
using ::testing::NiceMock;

namespace mock_detail {
// The mock spells the interface's own type names, as in vsomeip/application.hpp.
// NOLINTNEXTLINE(google-build-using-namespace): scoped to the mock's namespace only
using namespace vsomeip;

/// Test double of the vsomeip application (every method of the vsomeip 3.6.1 interface).
class MockApplication : public application {
   public:
    MOCK_METHOD(const std::string&, get_name, (), (const, override));
    MOCK_METHOD(client_t, get_client, (), (const, override));
    MOCK_METHOD(diagnosis_t, get_diagnosis, (), (const, override));
    MOCK_METHOD(bool, init, (), (override));
    MOCK_METHOD(void, start, (), (override));
    MOCK_METHOD(void, stop, (), (override));
    MOCK_METHOD(void, process, (int), (override));
    MOCK_METHOD(security_mode_e, get_security_mode, (), (const, override));
    MOCK_METHOD(void, offer_service, (service_t, instance_t, major_version_t, minor_version_t),
                (override));
    MOCK_METHOD(void, stop_offer_service, (service_t, instance_t, major_version_t, minor_version_t),
                (override));
    MOCK_METHOD(void, offer_event,
                (service_t, instance_t, event_t, const std::set<eventgroup_t>&, event_type_e,
                 std::chrono::milliseconds, bool, bool, const epsilon_change_func_t&,
                 reliability_type_e),
                (override));
    MOCK_METHOD(void, stop_offer_event, (service_t, instance_t, event_t), (override));
    MOCK_METHOD(void, request_service, (service_t, instance_t, major_version_t, minor_version_t),
                (override));
    MOCK_METHOD(void, release_service, (service_t, instance_t), (override));
    MOCK_METHOD(void, request_event,
                (service_t, instance_t, event_t, const std::set<eventgroup_t>&, event_type_e,
                 reliability_type_e),
                (override));
    MOCK_METHOD(void, release_event, (service_t, instance_t, event_t), (override));
    MOCK_METHOD(void, subscribe, (service_t, instance_t, eventgroup_t, major_version_t, event_t),
                (override));
    MOCK_METHOD(void, unsubscribe, (service_t, instance_t, eventgroup_t), (override));
    MOCK_METHOD(bool, is_available, (service_t, instance_t, major_version_t, minor_version_t),
                (const, override));
    MOCK_METHOD(bool, are_available,
                (available_t&, service_t, instance_t, major_version_t, minor_version_t),
                (const, override));
    MOCK_METHOD(void, send, (std::shared_ptr<message>), (override));
    MOCK_METHOD(void, notify, (service_t, instance_t, event_t, std::shared_ptr<payload>, bool),
                (const, override));
    MOCK_METHOD(void, notify_one,
                (service_t, instance_t, event_t, std::shared_ptr<payload>, client_t, bool),
                (const, override));
    MOCK_METHOD(void, register_state_handler, (const state_handler_t&), (override));
    MOCK_METHOD(void, unregister_state_handler, (), (override));
    MOCK_METHOD(void, register_message_handler,
                (service_t, instance_t, method_t, const message_handler_t&), (override));
    MOCK_METHOD(void, unregister_message_handler, (service_t, instance_t, method_t), (override));
    MOCK_METHOD(void, register_availability_handler,
                (service_t, instance_t, const availability_handler_t&, major_version_t,
                 minor_version_t),
                (override));
    MOCK_METHOD(void, unregister_availability_handler,
                (service_t, instance_t, major_version_t, minor_version_t), (override));
    MOCK_METHOD(void, register_subscription_handler,
                (service_t, instance_t, eventgroup_t, const subscription_handler_t&), (override));
    MOCK_METHOD(void, register_async_subscription_handler,
                (service_t, instance_t, eventgroup_t, const async_subscription_handler_t&),
                (override));
    MOCK_METHOD(void, unregister_subscription_handler, (service_t, instance_t, eventgroup_t),
                (override));
    MOCK_METHOD(void, clear_all_handler, (), (override));
    MOCK_METHOD(bool, is_routing, (), (const, override));
    MOCK_METHOD(void, set_routing_state, (routing_state_e), (override));
    MOCK_METHOD(void, unsubscribe, (service_t, instance_t, eventgroup_t, event_t), (override));
    MOCK_METHOD(void, register_subscription_status_handler,
                (service_t, instance_t, eventgroup_t, event_t, subscription_status_handler_t, bool),
                (override));
    MOCK_METHOD(void, unregister_subscription_status_handler,
                (service_t, instance_t, eventgroup_t, event_t), (override));
    MOCK_METHOD(void, get_offered_services_async, (offer_type_e, const offered_services_handler_t&),
                (override));
    MOCK_METHOD(void, set_watchdog_handler, (const watchdog_handler_t&, std::chrono::seconds),
                (override));
    MOCK_METHOD(void, set_sd_acceptance_required, (const remote_info_t&, const std::string&, bool),
                (override));
    MOCK_METHOD(void, set_sd_acceptance_required, (const sd_acceptance_map_type_t&, bool),
                (override));
    MOCK_METHOD(sd_acceptance_map_type_t, get_sd_acceptance_required, (), (override));
    MOCK_METHOD(void, register_sd_acceptance_handler, (const sd_acceptance_handler_t&), (override));
    MOCK_METHOD(void, register_reboot_notification_handler, (const reboot_notification_handler_t&),
                (override));
    MOCK_METHOD(void, register_routing_ready_handler, (const routing_ready_handler_t&), (override));
    MOCK_METHOD(void, register_routing_state_handler, (const routing_state_handler_t&), (override));
    MOCK_METHOD(bool, update_service_configuration,
                (service_t, instance_t, std::uint16_t, bool, bool, bool), (override));
    MOCK_METHOD(void, update_security_policy_configuration,
                (uint32_t, uint32_t, std::shared_ptr<policy>, std::shared_ptr<payload>,
                 const security_update_handler_t&),
                (override));
    MOCK_METHOD(void, remove_security_policy_configuration,
                (uint32_t, uint32_t, const security_update_handler_t&), (override));
    MOCK_METHOD(void, register_subscription_handler,
                (service_t, instance_t, eventgroup_t, const subscription_handler_ext_t&),
                (override));
    MOCK_METHOD(void, register_async_subscription_handler,
                (service_t, instance_t, eventgroup_t, const async_subscription_handler_ext_t&),
                (override));
    MOCK_METHOD(void, subscribe_with_debounce,
                (service_t, instance_t, eventgroup_t, major_version_t, event_t,
                 const debounce_filter_t&),
                (override));
    MOCK_METHOD(void, register_message_acceptance_handler, (const message_acceptance_handler_t&),
                (override));
    MOCK_METHOD((std::map<std::string, std::string>), get_additional_data, (const std::string&),
                (override));
    MOCK_METHOD(void, register_availability_handler,
                (service_t, instance_t, const availability_state_handler_t&, major_version_t,
                 minor_version_t),
                (override));
    MOCK_METHOD(void, register_subscription_handler,
                (service_t, instance_t, eventgroup_t, const subscription_handler_sec_t&),
                (override));
    MOCK_METHOD(void, register_async_subscription_handler,
                (service_t, instance_t, eventgroup_t, async_subscription_handler_sec_t),
                (override));
    MOCK_METHOD(void, register_message_handler_ext,
                (service_t, instance_t, method_t, const message_handler_t&,
                 handler_registration_type_e),
                (override));
    MOCK_METHOD(std::shared_ptr<configuration>, get_configuration, (), (const, override));
    MOCK_METHOD(std::shared_ptr<policy_manager>, get_policy_manager, (), (const, override));
};
}  // namespace mock_detail
using mock_detail::MockApplication;

constexpr char const* kServiceTypeName = "remote_service";
constexpr std::uint16_t kServiceId = 0x4321;
constexpr std::uint16_t kInstanceId = 0x0001;
constexpr std::uint8_t kVersionMajor = 1;

class RemoteNetworkServiceTest : public ::testing::Test {
   protected:
    /// One remote instance of a service type with the given events: {event id, eventgroup ids};
    /// std::nullopt leaves eventgroup_ids out of the configuration.
    void configure(
        std::vector<std::pair<std::uint16_t, std::optional<std::vector<std::uint16_t>>>> const&
            events) {
        flatbuffers::FlatBufferBuilder builder;
        std::vector<flatbuffers::Offset<mw_someip_config::Event>> event_offsets;
        for (auto const& [event_id, groups] : events) {
            auto const name = "event_" + std::to_string(event_id);
            event_offsets.push_back(mw_someip_config::CreateEventDirect(
                builder, event_id, name.c_str(), mw_someip_config::SerializationConfig_NONE, 0,
                groups.has_value() ? &*groups : nullptr));
        }
        std::vector<flatbuffers::Offset<mw_someip_config::ServiceInstance>> instances{
            mw_someip_config::CreateServiceInstanceDirect(builder, "test/remote", kInstanceId)};
        std::vector<flatbuffers::Offset<mw_someip_config::ServiceType>> service_types{
            mw_someip_config::CreateServiceTypeDirect(builder, kServiceTypeName, kServiceId,
                                                      kVersionMajor, 0, &event_offsets, nullptr,
                                                      nullptr, &instances)};
        builder.Finish(mw_someip_config::CreateRootDirect(builder, &service_types));

        buffer_ = std::make_shared<std::vector<std::uint8_t>>(
            builder.GetBufferPointer(), builder.GetBufferPointer() + builder.GetSize());
        auto const* root = mw_someip_config::GetRoot(buffer_->data());
        service_type_config_ = std::shared_ptr<const mw_someip_config::ServiceType>(
            buffer_, root->service_types()->Get(0));
        service_instance_config_ = std::shared_ptr<const mw_someip_config::ServiceInstance>(
            buffer_, service_type_config_->remote_service_instances()->Get(0));
    }

    std::unique_ptr<RemoteNetworkService> create_service() {
        auto result = RemoteNetworkService::Create(service_instance_config_, service_type_config_,
                                                   app_, *runtime_);
        EXPECT_TRUE(result.has_value());
        return result.has_value() ? std::move(result).value() : nullptr;
    }

    /// Records, in call order, the eventgroups that setup_vsomeip() subscribes (whole groups:
    /// any event).
    std::vector<vsomeip::eventgroup_t> const& record_subscriptions() {
        ON_CALL(*app_, subscribe(kServiceId, kInstanceId, _, kVersionMajor, vsomeip::ANY_EVENT))
            .WillByDefault([this](auto, auto, vsomeip::eventgroup_t group, auto, auto) {
                subscribed_.push_back(group);
            });
        return subscribed_;
    }

    std::vector<vsomeip::eventgroup_t> subscribed_;
    std::shared_ptr<std::vector<std::uint8_t>> buffer_;
    std::shared_ptr<const mw_someip_config::ServiceType> service_type_config_;
    std::shared_ptr<const mw_someip_config::ServiceInstance> service_instance_config_;
    std::shared_ptr<NiceMock<MockApplication>> app_ = std::make_shared<NiceMock<MockApplication>>();
    socom::Runtime::Uptr runtime_ = socom::create_runtime();
};

// The configuration contract (mw_someip_config.fbs, Event.eventgroup_ids): the eventgroups an event
// belongs to, used for SubscribeEventgroup handling; the event ID is only the fallback when none is
// configured. The offer side (Routing::SetupOfferings) follows it; the subscribe side must too.
TEST_F(RemoteNetworkServiceTest, SubscribesTheConfiguredEventgroups) {
    RecordProperty("TestType", "interface-test");
    RecordProperty("DerivationTechnique", "design-analysis");
    // 0x8001 in group 2, 0x8002 in groups 2 and 5, 0x8003 in group 6: no group equals an event ID.
    // 0x8004 has no group configured, so it falls back to its event ID.
    configure({{0x8001, {{2}}}, {0x8002, {{2, 5}}}, {0x8003, {{6}}}, {0x8004, std::nullopt}});
    auto const& subscribed = record_subscriptions();
    EXPECT_CALL(*app_, subscribe(_, _, _, _, _)).Times(4);
    EXPECT_CALL(*app_, request_event(kServiceId, kInstanceId, 0x8001,
                                     std::set<vsomeip::eventgroup_t>{2}, _, _));
    EXPECT_CALL(*app_, request_event(kServiceId, kInstanceId, 0x8002,
                                     std::set<vsomeip::eventgroup_t>{2, 5}, _, _));
    EXPECT_CALL(*app_, request_event(kServiceId, kInstanceId, 0x8003,
                                     std::set<vsomeip::eventgroup_t>{6}, _, _));
    EXPECT_CALL(*app_, request_event(kServiceId, kInstanceId, 0x8004,
                                     std::set<vsomeip::eventgroup_t>{0x8004}, _, _));
    auto const service = create_service();
    ASSERT_NE(service, nullptr);

    service->setup_vsomeip();

    // Each group once, although events 0x8001 and 0x8002 share group 2.
    EXPECT_THAT(subscribed, ::testing::UnorderedElementsAre(2, 5, 6, 0x8004));
}

// The schema's "If empty" covers both an absent list and a present, empty one (as in routing.cpp).
TEST_F(RemoteNetworkServiceTest, SubscribesTheEventIdAsGroupWhenNoEventgroupIsConfigured) {
    RecordProperty("TestType", "interface-test");
    RecordProperty("DerivationTechnique", "design-analysis");
    configure({{0x8001, std::nullopt}, {0x8002, std::vector<std::uint16_t>{}}});
    auto const& subscribed = record_subscriptions();
    EXPECT_CALL(*app_, subscribe(_, _, _, _, _)).Times(2);
    EXPECT_CALL(*app_, request_event(kServiceId, kInstanceId, 0x8001,
                                     std::set<vsomeip::eventgroup_t>{0x8001}, _, _));
    EXPECT_CALL(*app_, request_event(kServiceId, kInstanceId, 0x8002,
                                     std::set<vsomeip::eventgroup_t>{0x8002}, _, _));
    auto const service = create_service();
    ASSERT_NE(service, nullptr);

    service->setup_vsomeip();

    EXPECT_THAT(subscribed, ::testing::UnorderedElementsAre(0x8001, 0x8002));
}

// vsomeip's contract for application::subscribe(): "Before calling subscribe it must register all
// events it interested in by calls to request_event." Two events share group 2 here, so subscribing
// group 2 right after the first event's request_event() would subscribe before the second is known.
TEST_F(RemoteNetworkServiceTest, RequestsEveryEventBeforeSubscribing) {
    RecordProperty("TestType", "interface-test");
    RecordProperty("DerivationTechnique", "design-analysis");
    configure({{0x8001, {{2}}}, {0x8002, {{2, 5}}}, {0x8003, {{6}}}});
    std::vector<char> calls;  // 'r' = request_event, 's' = subscribe, in call order
    ON_CALL(*app_, request_event(kServiceId, kInstanceId, _, _, _, _))
        .WillByDefault(
            [&calls](auto, auto, auto, auto const&, auto, auto) { calls.push_back('r'); });
    ON_CALL(*app_, subscribe(kServiceId, kInstanceId, _, kVersionMajor, vsomeip::ANY_EVENT))
        .WillByDefault([&calls](auto, auto, auto, auto, auto) { calls.push_back('s'); });
    auto const service = create_service();
    ASSERT_NE(service, nullptr);

    service->setup_vsomeip();

    EXPECT_EQ(std::count(calls.begin(), calls.end(), 'r'), 3);
    auto const first_subscribe = std::find(calls.begin(), calls.end(), 's');
    ASSERT_NE(first_subscribe, calls.end());
    EXPECT_EQ(std::find(first_subscribe, calls.end(), 'r'), calls.end());
}

}  // namespace
}  // namespace score::someipd
