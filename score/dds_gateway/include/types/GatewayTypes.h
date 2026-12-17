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
#ifndef DDS_GATEWAY_TYPES_GATEWAY_TYPES_H
#define DDS_GATEWAY_TYPES_GATEWAY_TYPES_H

#include <cstddef>
#include <cstdint>
#include <tuple>

namespace dds_gateway::service {

using ProviderId = std::uint16_t;
using ServiceId = std::uint16_t;
using InstanceId = std::uint16_t;
using EventId = std::uint16_t;

using RouteIndex = std::uint32_t;
using ConnectionEpoch = std::uint64_t;

struct ServiceKey final {
    ServiceId service_id{};
    InstanceId instance_id{};

    friend bool operator==(
        const ServiceKey& lhs,
        const ServiceKey& rhs) noexcept
    {
        return std::tie(
                   lhs.service_id,
                   lhs.instance_id)
             == std::tie(
                   rhs.service_id,
                   rhs.instance_id);
    }

    friend bool operator<(
        const ServiceKey& lhs,
        const ServiceKey& rhs) noexcept
    {
        return std::tie(
                   lhs.service_id,
                   lhs.instance_id)
             < std::tie(
                   rhs.service_id,
                   rhs.instance_id);
    }
};

struct ProviderKey final {
    ProviderId provider_id{};
    ServiceKey service{};

    friend bool operator==(
        const ProviderKey& lhs,
        const ProviderKey& rhs) noexcept
    {
        return std::tie(
                   lhs.provider_id,
                   lhs.service)
             == std::tie(
                   rhs.provider_id,
                   rhs.service);
    }

    friend bool operator<(
        const ProviderKey& lhs,
        const ProviderKey& rhs) noexcept
    {
        return std::tie(
                   lhs.provider_id,
                   lhs.service.service_id,
                   lhs.service.instance_id)
             < std::tie(
                   rhs.provider_id,
                   rhs.service.service_id,
                   rhs.service.instance_id);
    }
};

struct EventKey final {
    ServiceKey service{};
    EventId event_id{};

    friend bool operator==(
        const EventKey& lhs,
        const EventKey& rhs) noexcept
    {
        return lhs.service == rhs.service &&
               lhs.event_id == rhs.event_id;
    }

    friend bool operator<(
        const EventKey& lhs,
        const EventKey& rhs) noexcept
    {
        return std::tie(
                   lhs.service.service_id,
                   lhs.service.instance_id,
                   lhs.event_id)
             < std::tie(
                   rhs.service.service_id,
                   rhs.service.instance_id,
                   rhs.event_id);
    }
};

struct ByteView final {
    const std::uint8_t* data{nullptr};
    std::size_t size{0};
};

} // namespace dds_gateway::service

#endif // DDS_GATEWAY_TYPES_GATEWAY_TYPES_H
