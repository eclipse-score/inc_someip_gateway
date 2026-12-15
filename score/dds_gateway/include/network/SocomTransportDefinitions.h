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
// Private to the SocomTransport library: the constants, wire formats and SOCom / mw::com set-up
// helpers of SocomTransport.cpp that do not need a transport object.

#ifndef DDS_GATEWAY_NETWORK_SOCOM_TRANSPORT_DEFINITIONS_H
#define DDS_GATEWAY_NETWORK_SOCOM_TRANSPORT_DEFINITIONS_H

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "score/dds_gateway/include/network/GatewayTransport.h"
#include "score/dds_gateway/include/network/TransportConfig.h"
#include "score/result/result.h"
#include "score/socom/client_connector.hpp"
#include "score/socom/server_connector.hpp"
#include "score/socom/service_interface_definition.hpp"

namespace dds_gateway::network::detail {

// -----------------------------------------------------------------------------------------------
// Sizes and limits. Every one is checked once, at startup, so a configuration that the libraries
// below cannot carry fails with a clear error instead of failing later without one.
// -----------------------------------------------------------------------------------------------

/// Every slot starts at a multiple of 8 bytes in its pool, so 8-byte CDR members of the next
/// slot stay naturally aligned.
inline constexpr std::size_t kSlotAlignment = 8U;
static_assert((kSlotAlignment & (kSlotAlignment - 1U)) == 0U,
              "AlignUp() needs a power-of-two alignment");

/// Native data event index; control uses its own shared service.
inline constexpr score::socom::Event_id kDataEventId = 0U;

bool CheckedAdd(std::size_t a, std::size_t b, std::size_t& sum) noexcept;
bool CheckedMultiply(std::size_t a, std::size_t b, std::size_t& product) noexcept;
/// Rounds `value` up to a multiple of `alignment` (a power of two).
bool AlignUp(std::size_t value, std::size_t alignment, std::size_t& aligned) noexcept;

/// gatewayd publishes mw::com -> DDS (server connector, real pool) and receives DDS -> mw::com;
/// ddsd does the opposite.
bool IsPublisher(TransportRole role, TransportDirection direction) noexcept;
std::string_view RoleName(TransportRole role) noexcept;
std::string_view DirectionName(TransportDirection direction) noexcept;
score::socom::Service_interface_identifier DirectionInterface(
    TransportDirection direction) noexcept;
// Shared control services are distinct from the per-route Data services.
score::socom::Service_interface_identifier ControlInterface() noexcept;

struct AvailabilityControl {
    MessageHeader header{};
    std::uint64_t token{0U};
    std::uint32_t operation{0U};
    std::uint32_t reserved{0U};
};
static_assert(sizeof(AvailabilityControl) == 32U);
inline constexpr std::size_t kSnapshotBytes = sizeof(AvailabilityControl);

// TODO: Introduce configurable control-plane timing policy.
//
// Configure and validate:
// - Heartbeat transmission interval.
// - Peer communication timeout.
// - Control allocation retry interval.
// - Availability acknowledgement timeout.
// - Maximum availability retry count.
//
// Derive timing values from system requirements and measured
// worst-case scheduling and communication latency.
//
// Reject invalid timing combinations during initialization.
// Keep timing configuration immutable during normal operation.
inline constexpr auto kHeartbeatInterval = std::chrono::milliseconds{100};
inline constexpr auto kPeerTimeout = std::chrono::milliseconds{500};

// Native heartbeat deployment is private to the gateway, not integrator configuration.
struct HeartbeatSample {
    std::uint64_t session;
    std::uint64_t sequence;
};

static_assert(sizeof(HeartbeatSample) == 16U);
inline constexpr const char* kHeartbeatNames[]{"bridged_dds_gw_heartbeat_g2d",
                                               "bridged_dds_gw_heartbeat_d2g"};

/// Registers the deployment of the two heartbeat services with mw::com, unless it exists already.
score::Result<void> RegisterHeartbeatDeployment();

/// "<provider>_<service>_<instance>": a service's SOCom instance name and the end of its
/// shared-memory names.
std::string InstanceName(const SdKey& key);

/// SOCom delivers std::byte; the gateway's ByteView holds std::uint8_t. Both are byte types, so
/// the same memory may be read through either pointer.
// TODO: AUTOSAR M5-2-8 (void* converted to an object pointer). The architect prefers this form to
// reinterpret_cast (A5-2-4); remove it when ByteView, or the new SOCom API, uses std::byte.
const std::uint8_t* AsUint8(const std::byte* bytes) noexcept;

/// Two SOCom events per connector and no methods: the application event id travels in the
/// MessageHeader.
score::socom::Server_service_interface_definition EventServerDefinition(
    TransportDirection direction);

/// Callbacks of a server connector that only publishes events. SOCom calls every callback
/// without checking it, so each one must exist even when it has nothing to do.
score::socom::Disabled_server_connector::Callbacks EventServerCallbacks();

/// Callbacks of a client connector that ignore everything; the caller replaces the ones it needs.
score::socom::Client_connector::Callbacks IgnoringClientCallbacks();

}  // namespace dds_gateway::network::detail

#endif  // DDS_GATEWAY_NETWORK_SOCOM_TRANSPORT_DEFINITIONS_H
