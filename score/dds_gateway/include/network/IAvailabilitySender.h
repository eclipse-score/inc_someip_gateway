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
#ifndef DDS_GATEWAY_NETWORK_I_AVAILABILITY_SENDER_H
#define DDS_GATEWAY_NETWORK_I_AVAILABILITY_SENDER_H

#include "score/dds_gateway/include/network/TransportConfig.h"

#include "score/result/result.h"

namespace dds_gateway::network {

/**
 * @brief Interface for controlling locally owned SOCom
 *        service availability
 *
 * The transport resolves the configured service identity
 * from its prepared resource table.
 *
 * Service availability is communicated through SOCom
 * connector state transitions, not data messages.
 */
class IAvailabilitySender
{
public:
    IAvailabilitySender() = default;

    virtual ~IAvailabilitySender() = default;

    IAvailabilitySender(
        const IAvailabilitySender&) = delete;

    IAvailabilitySender& operator=(
        const IAvailabilitySender&) = delete;

    /**
     * @brief Enable or disable the outgoing SOCom server
     *        associated with a configured service.
     *
     * @param service_index Pre-resolved service resource.
     * @param available true when offered; false when withdrawn.
     *
     * @return Success when the local SOCom state transition
     *         completes successfully.
     *
     * @note Service availability is delivered to the peer
     *        through SOCom connector state callbacks.
     */
    virtual score::Result<void> SendAvailability(
        ServiceIndex service_index,
        bool available) = 0;
};

} // namespace dds_gateway::network

#endif // DDS_GATEWAY_NETWORK_I_AVAILABILITY_SENDER_H
