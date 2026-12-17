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
#ifndef DDS_GATEWAY_NETWORK_TRANSPORT_CONFIG_H
#define DDS_GATEWAY_NETWORK_TRANSPORT_CONFIG_H

#include <cstddef>
#include <cstdint>
#include <string>
#include <tuple>
#include <limits>

namespace dds_gateway::network {

struct SdKey final {
    std::uint16_t provider_id{};
    std::uint16_t service_id{};
    std::uint16_t instance_id{};

    friend bool operator==(
        const SdKey& a,
        const SdKey& b) noexcept
    {
        return std::tie(
            a.provider_id,
            a.service_id,
            a.instance_id)
            ==
            std::tie(
                b.provider_id,
                b.service_id,
                b.instance_id);
    }

    friend bool operator<(
        const SdKey& a,
        const SdKey& b) noexcept
    {
        return std::tie(
            a.provider_id,
            a.service_id,
            a.instance_id)
            <
            std::tie(
                b.provider_id,
                b.service_id,
                b.instance_id);
    }
};

enum class TransportRole {
    kGatewayd,
    kDdsd
};

/**
 * @brief Static configuration for the SOCom IPC transport.
 *
 * Shared-memory resources are derived per configured service
 * during PrepareStorage().
 *
 * The configuration does not contain a global slot size,
 * a global slot count, or precomputed service-key lists.
 */
// TODO: nothing defines the slot count of each service: RuntimeCapacity has no
// such field and this struct has only the min/max limits.
struct TransportConfig final
{
    std::string channel_name{"dds_gateway_ipc"};

    /**
     * @brief Maximum permitted IPC message size in bytes.
     *
     * Includes gateway message framing and CDR payload.
     */
    std::size_t max_ipc_message_bytes{32768U};

    /**
     * @brief Minimum slots allocated per service resource.
     */
    std::size_t min_slots_per_service{2U};

    /**
     * @brief Maximum slots permitted per service resource.
     */
    std::size_t max_slots_per_service{256U};

    /**
     * @brief Maximum total SHM budget for this process.
     *
     * Zero disables this additional aggregate limit.
     */
    std::size_t max_total_shm_bytes{0U};
};

/**
 * @brief Logical direction of data through DDS Gateway.
 *
 * This is independent of the SOCom endpoint role.
 *
 * gatewayd:
 *   kMwcomToDds -> SOCom server
 *   kDdsToMwcom -> SOCom client
 *
 * ddsd:
 *   kMwcomToDds -> SOCom client
 *   kDdsToMwcom -> SOCom server
 */
enum class TransportDirection : std::uint8_t {
    kMwcomToDds,
    kDdsToMwcom
};

/**
 * @brief Index of a preconfigured SOCom service resource.
 *
 * Assigned during PrepareStorage() and resolved before Start().
 * Used for direct resource-table access during runtime.
 *
 * Valid only for the SocomTransport instance that issued it.
 * Invalidated by ReleaseResources().
 */
using ServiceIndex = std::uint32_t;

inline constexpr ServiceIndex kInvalidServiceIndex =
    std::numeric_limits<ServiceIndex>::max();

} // namespace dds_gateway::network

#endif // DDS_GATEWAY_NETWORK_TRANSPORT_CONFIG_H
