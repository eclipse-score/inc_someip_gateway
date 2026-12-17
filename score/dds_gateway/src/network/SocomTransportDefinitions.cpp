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

#include "score/dds_gateway/include/network/SocomTransportDefinitions.h"

#include <limits>
#include <string>
#include <utility>

#include "score/json/json_parser.h"
#include "score/mw/com/runtime.h"
#include "score/socom/error.hpp"

namespace dds_gateway::network::detail {
namespace {

namespace socom = score::socom;
namespace mw = score::mw::com::impl;

// SOCom service naming:
//
// Both daemons derive identical service names from
// the configured service identities.
//
// Interface: one per communication direction.
//
// Instance: one per configured application service
// ("<provider>_<service>_<instance>").
//
// Process-level connection monitoring is independent
// of application service names.

constexpr const char kGatewaydToDdsd[] = "dds_gw.gatewayd_to_ddsd";
constexpr const char kDdsdToGatewayd[] = "dds_gw.ddsd_to_gatewayd";

}  // namespace

bool CheckedAdd(std::size_t a, std::size_t b, std::size_t& sum) noexcept {
    if (a > (std::numeric_limits<std::size_t>::max() - b)) {
        return false;
    }
    sum = a + b;
    return true;
}

bool CheckedMultiply(std::size_t a, std::size_t b, std::size_t& product) noexcept {
    if ((a != 0U) && (b > (std::numeric_limits<std::size_t>::max() / a))) {
        return false;
    }
    product = a * b;
    return true;
}

bool AlignUp(std::size_t value, std::size_t alignment, std::size_t& aligned) noexcept {
    std::size_t padded{0U};
    if (!CheckedAdd(value, alignment - 1U, padded)) {
        return false;
    }
    aligned = padded & ~(alignment - 1U);
    return true;
}

bool IsPublisher(TransportRole role, TransportDirection direction) noexcept {
    return (role == TransportRole::kGatewayd) == (direction == TransportDirection::kMwcomToDds);
}

std::string_view RoleName(TransportRole role) noexcept {
    return (role == TransportRole::kGatewayd) ? std::string_view{"gatewayd"}
                                              : std::string_view{"ddsd"};
}

std::string_view DirectionName(TransportDirection direction) noexcept {
    return (direction == TransportDirection::kMwcomToDds) ? std::string_view{"mw::com->DDS"}
                                                          : std::string_view{"DDS->mw::com"};
}

socom::Service_interface_identifier DirectionInterface(TransportDirection direction) noexcept {
    return {(direction == TransportDirection::kMwcomToDds) ? kGatewaydToDdsd : kDdsdToGatewayd,
            socom::LiteralTag{},
            {1U, 0U}};
}

socom::Service_interface_identifier ControlInterface() noexcept {
    return {"dds_gw.availability_control", socom::LiteralTag{}, {1U, 0U}};
}

score::Result<void> RegisterHeartbeatDeployment() {
    score::json::List types{};
    score::json::List instances{};

    for (std::uint16_t i = 0U; i < 2U; ++i) {
        const std::string name{kHeartbeatNames[i]};

        auto spec = mw::InstanceSpecifier::Create(std::string{name});

        if (!spec.has_value()) {
            return score::Unexpected{spec.error()};
        }

        auto ids = score::mw::com::runtime::ResolveInstanceIDs(spec.value());

        if (ids.has_value() && !ids.value().empty()) {
            continue;
        }

        // Service type version.
        score::json::Object type_version{};

        type_version["major"] = std::uint32_t{1U};
        type_version["minor"] = std::uint32_t{0U};

        // Service type event.
        score::json::Object event{};

        event["eventName"] = std::string{"Heartbeat"};
        event["eventId"] = std::uint16_t{1U};

        score::json::List events{};
        events.emplace_back(std::move(event));

        // Service type binding.
        score::json::Object binding{};

        binding["binding"] = std::string{"SHM"};
        binding["serviceId"] = static_cast<std::uint16_t>(0xC402U + i);
        binding["events"] = std::move(events);

        score::json::List bindings{};
        bindings.emplace_back(std::move(binding));

        // Service type configuration.
        score::json::Object type{};

        type["serviceTypeName"] = name;
        type["version"] = std::move(type_version);
        type["bindings"] = std::move(bindings);

        types.emplace_back(std::move(type));

        // Service instance event deployment.
        score::json::Object deployed_event{};

        deployed_event["eventName"] = std::string{"Heartbeat"};
        deployed_event["numberOfSampleSlots"] = std::uint16_t{4U};
        deployed_event["maxSubscribers"] = std::uint8_t{1U};

        score::json::List deployed_events{};
        deployed_events.emplace_back(std::move(deployed_event));

        // Service instance binding deployment.
        score::json::Object deployment{};

        deployment["instanceId"] = std::uint16_t{1U};
        deployment["asil-level"] = std::string{"QM"};
        deployment["binding"] = std::string{"SHM"};
        deployment["events"] = std::move(deployed_events);

        score::json::List deployments{};
        deployments.emplace_back(std::move(deployment));

        // Service instance version.
        // A separate object is required because
        // score::json::Any is move-only.
        score::json::Object instance_version{};

        instance_version["major"] = std::uint32_t{1U};
        instance_version["minor"] = std::uint32_t{0U};

        // Service instance configuration.
        score::json::Object instance{};

        instance["instanceSpecifier"] = name;
        instance["serviceTypeName"] = name;
        instance["version"] = std::move(instance_version);
        instance["instances"] = std::move(deployments);

        instances.emplace_back(std::move(instance));
    }

    // Both heartbeat services are already registered.
    if (types.empty()) {
        return {};
    }

    // Register the heartbeat deployment with mw::com.
    score::json::Object config{};

    config["serviceTypes"] = std::move(types);
    config["serviceInstances"] = std::move(instances);

    return score::mw::com::runtime::AddConfiguration(score::json::Any{std::move(config)});
}

std::string InstanceName(const SdKey& key) {
    return std::to_string(key.provider_id) + '_' + std::to_string(key.service_id) + '_' +
           std::to_string(key.instance_id);
}

const std::uint8_t* AsUint8(const std::byte* bytes) noexcept {
    return static_cast<const std::uint8_t*>(static_cast<const void*>(bytes));
}

socom::Server_service_interface_definition EventServerDefinition(TransportDirection direction) {
    return socom::Server_service_interface_definition{
        DirectionInterface(direction), socom::to_num_of_methods(0), socom::to_num_of_events(1)};
}

socom::Disabled_server_connector::Callbacks EventServerCallbacks() {
    socom::Disabled_server_connector::Callbacks callbacks{};
    callbacks.on_method_call =
        [](socom::Enabled_server_connector&, socom::Method_id, socom::Payload,
           socom::Method_call_reply_data_opt) noexcept -> socom::Method_invocation::Uptr {
        return nullptr;
    };
    callbacks.on_event_subscription_change = [](socom::Enabled_server_connector&, socom::Event_id,
                                                socom::Event_state) noexcept {};
    callbacks.on_event_update_request = [](socom::Enabled_server_connector&,
                                           socom::Event_id) noexcept {};
    callbacks.on_method_call_payload_allocate =
        [](socom::Enabled_server_connector&,
           socom::Method_id) noexcept -> score::Result<socom::Writable_payload> {
        return score::MakeUnexpected(socom::Error::runtime_error_request_rejected);
    };
    return callbacks;
}

socom::Client_connector::Callbacks IgnoringClientCallbacks() {
    socom::Client_connector::Callbacks callbacks{};
    callbacks.on_service_state_change =
        [](const socom::Client_connector&, socom::Service_state,
           const socom::Server_service_interface_definition&) noexcept {};
    callbacks.on_event_update = [](const socom::Client_connector&, socom::Event_id,
                                   socom::Payload) noexcept {};
    callbacks.on_event_requested_update = [](const socom::Client_connector&, socom::Event_id,
                                             socom::Payload) noexcept {};
    callbacks.on_event_payload_allocate =
        [](const socom::Client_connector&,
           socom::Event_id) noexcept -> score::Result<socom::Writable_payload> {
        return score::MakeUnexpected(socom::Error::runtime_error_request_rejected);
    };
    return callbacks;
}

}  // namespace dds_gateway::network::detail
