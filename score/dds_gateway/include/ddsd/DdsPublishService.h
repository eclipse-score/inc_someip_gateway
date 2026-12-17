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
#ifndef DDS_GATEWAY_DDSD_DDS_PUBLISH_SERVICE_H
#define DDS_GATEWAY_DDSD_DDS_PUBLISH_SERVICE_H

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>
#include "score/dds_gateway/include/configparser/Config.h"
#include "score/dds_gateway/include/runtime/RuntimeCapacity.h"
#include "score/dds_gateway/include/ddsd/CallbackDrain.h"
#include "score/dds_gateway/include/ddsd/DdsdTopology.h"
#include "score/dds_gateway/include/network/ISocomControl.h"
#include "score/dds_gateway/include/types/GatewayTypes.h"
#include "score/result/result.h"

namespace dds_gateway::ddsd {

/**
 * @brief DDS writers for gatewayd -> ddsd -> DDS routes.
 *
 * @details All writers and route entries are created from
 * config.mwcom_to_dds_routes before transport Start(). There is no runtime
 * writer creation. Transport callback registration is performed by DdsdRuntime
 * and forwarded to OnGatewayMessage(), rather than installed by this class.
 */
class DdsPublishService final {
public:
    /** @brief Immutable route to one or more DDS-domain writers. */
    struct WriterRoute final {
        service::ProviderKey provider{};
        service::EventId event_id{};
        service::RouteIndex route_index{};
        std::vector<std::unique_ptr<dds::IDdsDataWriter>> writers;
    };

    /**
     * @brief Construct the preconfigured writer registry.
     * @param config Shared parsed configuration; read only during creation.
     * @param domains Initialized DDS domain registry.
     * @param topics Initialized DDS topic registry.
     * @param capacity Finalized gateway runtime capacity.
     * @return Fully initialized publisher or an error.
     */
    static score::Result<std::unique_ptr<DdsPublishService>> Create(
        const config::ParsedConfig& config, DomainMap& domains, TopicMap& topics,
        const runtime::RuntimeCapacity& capacity);

    /**
     * @brief Forward one borrowed CDR sample to configured DDS writers.
     * @param provider Provider from the SOCom envelope.
     * @param service_key Service and instance from the SOCom envelope.
     * @param event_id Event identity from the SOCom envelope.
     * @param payload Borrowed bytes, valid only for this call.
     * @note Called from transport callback context; must not block on startup
     * or create endpoints. A configured route may fan out to several domains.
     */
    void OnGatewayMessage(service::ProviderId provider,
                          service::ServiceKey service_key,
                          service::EventId event_id,
                          service::ByteView payload);

    /** @brief Reject further callbacks and drain admitted callbacks. */
    score::Result<void> StopAndDrain() noexcept;
    ~DdsPublishService() noexcept;
    DdsPublishService(const DdsPublishService&) = delete;
    DdsPublishService& operator=(const DdsPublishService&) = delete;

private:
    DdsPublishService() = default;
    CallbackDrain callback_drain_;
    std::vector<WriterRoute> routes_;
};
}  // namespace dds_gateway::ddsd
#endif  // DDS_GATEWAY_DDSD_DDS_PUBLISH_SERVICE_H
