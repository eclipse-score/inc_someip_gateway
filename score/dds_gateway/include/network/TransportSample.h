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
#ifndef DDS_GATEWAY_NETWORK_TRANSPORT_SAMPLE_H
#define DDS_GATEWAY_NETWORK_TRANSPORT_SAMPLE_H

#include "score/dds_gateway/include/network/TransportConfig.h"
#include "score/dds_gateway/include/types/GatewayTypes.h"

#include "score/socom/payload.hpp"

#include <cstdint>
#include <optional>
#include <utility>

namespace dds_gateway::network
{

class SocomTransport;

/**
 * @brief Owns a writable transport sample and its
 *        associated transport lifetime lease.
 *
 * The sample keeps the underlying SOCom resources alive
 * between Allocate() and SendSample(), including during
 * serialization and error handling.
 *
 * A sample is move-only. Moving transfers both the
 * writable payload and its lifetime lease.
 *
 * @note The allocating transport must remain alive until
 *       all outstanding samples have been released.
 */
class TransportSample final
{
public:
    using Payload = score::socom::Writable_payload;

    TransportSample(const TransportSample&) = delete;

    TransportSample& operator=(
        const TransportSample&) = delete;

    TransportSample(TransportSample&& other) noexcept;

    TransportSample& operator=(
        TransportSample&& other) noexcept;

    ~TransportSample() noexcept;

    /**
     * @brief Whether this sample still owns a payload.
     */
    [[nodiscard]]
    bool IsValid() const noexcept;

    /**
     * @brief Access the writable SOCom memory.
     *
     * @pre IsValid() returns true.
     *
     * The returned view must not outlive this sample
     * or be accessed after ownership is transferred.
     */
    [[nodiscard]]
    auto wdata() noexcept
    {
        return payload_->wdata();
    }

private:
    friend class SocomTransport;

    using ReleaseFunction = void (*)(void*) noexcept;

    /**
     * @brief Construct a sample after successful allocation.
     *
     * Only the transport may establish sample ownership.
     */
    TransportSample(
        Payload&& payload,
        void* owner,
        ReleaseFunction release,
        ServiceIndex service_index,
        service::EventId event,
        std::uint64_t generation) noexcept;

    /**
     * @brief Release the payload before releasing its lease.
     */
    void Reset() noexcept;

    // Explicit destruction is required before the
    // lifetime lease is released.
    std::optional<Payload> payload_;

    // Identity and lifetime callback of allocating transport.
    void* owner_{nullptr};

    ReleaseFunction release_{nullptr};

    // Routing metadata established during Allocate().
    ServiceIndex service_index_{kInvalidServiceIndex};

    service::EventId event_{};

    // Identifies the service offer under which the
    // writable payload was allocated.
    std::uint64_t generation_{0U};
};

} // namespace dds_gateway::network

#endif // DDS_GATEWAY_NETWORK_TRANSPORT_SAMPLE_H
