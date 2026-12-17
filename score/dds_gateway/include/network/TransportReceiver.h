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
#ifndef DDS_GATEWAY_NETWORK_TRANSPORT_RECEIVER_H
#define DDS_GATEWAY_NETWORK_TRANSPORT_RECEIVER_H

#include "score/dds_gateway/include/types/GatewayTypes.h"

#include <functional>

namespace dds_gateway::network {

/**
 * @brief Application callbacks for incoming SOCom data
 *        and per-service availability.
 *
 * Implemented by SocomTransport in gatewayd and ddsd.
 *
 * All handlers must be registered before Start().
 *
 * Callbacks may execute on SOCom-owned threads and must
 * be safe against concurrent invocation.
 *
 * The incoming ByteView is borrowed from SOCom.
 * Its underlying memory is valid only for the duration
 * of the callback.
 *
 * Handlers must not:
 * - Retain the borrowed ByteView beyond the callback.
 * - Block indefinitely.
 * - Destroy or disable the connector invoking them.
 * - Initiate shutdown that waits for their own completion.
 *
 * Callback targets must remain alive until
 * StopIngressAndDrain() completes.
 */
class TransportReceiver
{
public:
    /**
     * @brief Incoming serialized CDR event callback.
     *
     * @param provider Provider identity from the validated
     *                 incoming service route.
     * @param service ServiceKey(service_id, instance_id).
     * @param event Event identifier.
     * @param cdr Read-only serialized CDR, excluding the
     *            gateway MessageHeader.
     *
     * The transport must validate the received message
     * against its configured connector and event mapping
     * before invoking this handler.
     */
    using DataHandler = std::function<void(
        service::ProviderId provider,
        service::ServiceKey service,
        service::EventId event,
        service::ByteView cdr)>;

    /**
     * @brief Per-service SOCom availability callback.
     *
     * @param provider Provider identifier.
     * @param service ServiceKey(service_id, instance_id).
     * @param available true when the peer SOCom service
     *                  becomes available.
     *
     * This is not a process-wide connection callback.
     *
     * The transport derives the identity from the
     * configured incoming SOCom connector.
     */
    // TODO: document the link-down contract: when the peer daemon dies, does each
    // remote service get available = false (today: yes, in no fixed order relative
    // to the link-down handler), or only the link-down handler?
    using AvailabilityHandler = std::function<void(
        service::ProviderId provider,
        service::ServiceKey service,
        bool available)>;

    TransportReceiver() noexcept = default;

    virtual ~TransportReceiver() noexcept = default;

    TransportReceiver(const TransportReceiver&) = delete;
    TransportReceiver& operator=(
        const TransportReceiver&) = delete;

    /**
     * @brief Register incoming CDR handler.
     *
     * @pre Called before Start().
     */
    virtual void SetDataHandler(
        DataHandler handler) noexcept = 0;

    /**
     * @brief Register per-service availability handler.
     *
     * @pre Called before Start().
     */
    virtual void SetAvailabilityHandler(
        AvailabilityHandler handler) noexcept = 0;
};

} // namespace dds_gateway::network

#endif // DDS_GATEWAY_NETWORK_TRANSPORT_RECEIVER_H
