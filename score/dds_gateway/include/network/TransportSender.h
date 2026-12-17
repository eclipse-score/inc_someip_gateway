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
#ifndef DDS_GATEWAY_NETWORK_TRANSPORT_SENDER_H
#define DDS_GATEWAY_NETWORK_TRANSPORT_SENDER_H

#include "score/dds_gateway/include/network/GatewayTransport.h"
#include "score/dds_gateway/include/network/TransportConfig.h"
#include "score/dds_gateway/include/types/GatewayTypes.h"
#include "score/dds_gateway/include/network/TransportSample.h"
#include "score/result/result.h"

#include "score/socom/payload.hpp"

#include <cstddef>

namespace dds_gateway::network {

/**
 * @brief Interface for publishing serialized CDR data
 *        between gatewayd and ddsd using SOCom.
 */
class TransportSender
{
public:
    using Sample = TransportSample;

    TransportSender() = default;
    virtual ~TransportSender() = default;

    TransportSender(const TransportSender&) = delete;
    TransportSender& operator=(const TransportSender&) = delete;

   /**
    * @brief Allocate writable SOCom memory for an outgoing event.
    *
    * The returned payload contains:
    *
    *   [16-byte MessageHeader][CDR capacity]
    *
    * The caller writes CDR into sample.wdata() starting
    * after sizeof(MessageHeader).
    *
    * @param service_index Pre-resolved outgoing service.
    * @param event Configured event ID.
    *
    * @return A move-only TransportSample owning a writable
    *         SOCom payload and its transport lifetime lease,
    *         or an error.
    *
    * @pre The transport is active.
    * @pre The outgoing server is enabled.
    * @pre The event belongs to this service.
    *
    * @note The returned payload owns its SOCom allocation.
    * @note No serialization occurs inside Allocate().
    */
   [[nodiscard]]
   virtual score::Result<Sample> Allocate(
       ServiceIndex service_index,
       service::EventId event) noexcept = 0;

   /**
    * @brief Publish an already serialized SOCom payload.
    *
    * The caller has already written CDR bytes after the
    * reserved MessageHeader area.
    *
    * The transport:
    * - validates service and event;
    * - validates the CDR length;
    * - writes the native 16-byte MessageHeader directly
    *   into the existing SOCom allocation;
    * - shrinks the payload to actual used length;
    * - publishes through the configured SOCom server.
    *
    * @pre The service and event match the Allocate() call.
    * @pre Service availability may change between Allocate()
    *       and SendSample().
    *       SendSample() rejects the sample if the service is
    *        no longer offered or its offer generation has changed.
    *
    * @note A successful return means local SOCom publication,
    *       not guaranteed remote DDS delivery.
    */
    // TransportSample retains the allocating transport identity,
    // service index, event ID and service offer generation.
    //
    // SendSample() validates this information before publishing
    // the payload through the configured SOCom connector.
    //
    // A sample retains its shared-memory slot until it is
    // published or destroyed. Callers must therefore release
    // unused samples promptly to avoid exhausting the configured
    // shared-memory slots.
    virtual score::Result<void> SendSample(
        ServiceIndex service_index,
        service::EventId event,
        Sample&& sample,
        std::size_t cdr_bytes) noexcept = 0;

    /**
     * @brief Maximum configured serialized CDR size for a service.
     *
     * This is the maximum of all configured event CDR bounds
     * belonging to the selected service.
     *
     * @param service_index Pre-resolved service resource.
     *
     * @return Service-specific maximum CDR bytes or an error.
     *
     * @note Excludes transport header and SOCom framing.
     * @note Actual serialized event size must still be checked.
     */
    virtual score::Result<std::size_t> MaxPayloadBytes(
        ServiceIndex service_index) const noexcept = 0;

    /**
     * @brief Reports whether the transport is operational.
     *
     * For gatewayd:
     * - Transport startup has completed.
     * - Shutdown has not started.
     * - A native IPC connection to DDSD has been observed.
     *
     * For DDSD:
     * - Transport startup has completed.
     * - The native IPC server is operational.
     * - Shutdown has not started.
     *
     * DDSD readiness is independent of the number of
     * connected IPC clients.
     *
     * @note Readiness does not imply that individual
     *       application services are available or that
     *       their events have been subscribed.
    */
    virtual bool IsReady() const noexcept = 0;
};

} // namespace dds_gateway::network

#endif // DDS_GATEWAY_NETWORK_TRANSPORT_SENDER_H
