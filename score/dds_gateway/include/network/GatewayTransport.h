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
#ifndef DDS_GATEWAY_NETWORK_GATEWAY_TRANSPORT_H
#define DDS_GATEWAY_NETWORK_GATEWAY_TRANSPORT_H

/// \file
/// Transport between gatewayd and ddsd.
///
/// This replaces the LoLa typed channel (DdsMessageTransfer.h) with SOCom +
/// the Gateway IPC binding. The API is deliberately shaped like the LoLa one
/// it replaces -- Allocate() / Send() on the sending side, a receive handler on
/// the receiving side -- so the call sites in the four service classes change
/// by name only.
///
/// WHY: when DDS becomes a full mw::com binding it will live *inside* mw::com
/// and still need to reach ddsd. A binding cannot depend on a sibling binding
/// (LoLa), so ddsd must be reachable by a mechanism that sits outside mw::com.
/// SOCom is that mechanism. One daemon, one door, two callers.

#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace dds_gateway::network
{

/// \brief Header prefixed to every routed data payload.
///
/// Native 16-byte header used between gatewayd and ddsd through
/// SOCom shared memory on the same ECU.

struct MessageHeader
{
    enum class Kind : std::uint16_t
    {
        kRouteData = 0U,    ///< A serialized CDR payload for a configured route.
        // Logical availability snapshot; event_id is 0 or 1.
        kServiceState = 1U
    };

    Kind kind{Kind::kRouteData};
    std::uint16_t provider_id{0U};  // Added for Multi-Instance / SD support
    std::uint16_t service_id{0U};
    std::uint16_t instance_id{0U};  // Added for Multi-Instance / SD support
    std::uint16_t event_id{0U};
    std::uint16_t reserved{0U};     // Reserved; sender initializes to zero
    std::uint32_t generation{0U}; ///< Logical availability transition sequence.
};

static_assert(sizeof(MessageHeader) == 16U, "MessageHeader must stay 16 bytes on the wire");
static_assert(std::is_trivially_copyable_v<MessageHeader>, "MessageHeader must be memcpy-able");

inline constexpr std::size_t kMessageHeaderBytes = sizeof(MessageHeader);

// Minimum serialized CDR encapsulation header size.
inline constexpr std::size_t kCdrEncapsulationBytes{4U};

/// \brief State of the link to the peer daemon.
///
/// Indicates whether the peer daemon is connected (kUp) or disconnected (kDown).
// TODO: unused since v2: link changes are reported through
// ISocomControl::SetLinkUpHandler() / SetLinkDownHandler(). Remove once confirmed.
enum class LinkState : std::uint8_t
{
    kDown = 0U,
    kUp = 1U
};

// =========================================================================
// 2. THE CONTROL MESSAGE PAYLOAD
// =========================================================================
// Logical service availability is carried by kServiceState.
enum class ServiceState : std::uint8_t {
    kUnavailable = 0U,
    kAvailable = 1U
};

}  // namespace dds_gateway::network

#endif  // DDS_GATEWAY_NETWORK_GATEWAY_TRANSPORT_H
