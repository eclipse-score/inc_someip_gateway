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

#ifndef DDS_GATEWAY_DDSD_DDS_SUBSCRIBE_SERVICE_H
#define DDS_GATEWAY_DDSD_DDS_SUBSCRIBE_SERVICE_H

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>
#include "score/dds_gateway/include/configparser/Config.h"
#include "score/dds_gateway/include/runtime/RuntimeCapacity.h"
#include "score/dds_gateway/include/ddsd/CallbackDrain.h"
#include "score/dds_gateway/include/ddsd/DdsdTopology.h"
#include "score/dds_gateway/include/ddsd/dds/IDdsSubscriber.h"
#include "score/dds_gateway/include/network/ISocomControl.h"
#include "score/dds_gateway/include/ddsd/SocomSampleSink.h"
#include "score/dds_gateway/include/network/TransportSender.h"
#include "score/dds_gateway/include/types/GatewayTypes.h"
#include "score/result/result.h"

namespace dds_gateway::ddsd {

/** @brief Stable callback context for one DDS -> mw::com route. */
struct SubscribeRouteContext final {
    service::ProviderId provider_id{};
    service::ServiceKey service{};
    service::EventId event_id{};
    service::RouteIndex route_index{};
    network::ServiceIndex service_index{network::kInvalidServiceIndex};
    std::unique_ptr<SocomSampleSink> sink;
    network::ServiceIndex socom_service_index{network::kInvalidServiceIndex};
    network::TransportSender* transport{nullptr}; ///< Non-owning; outlives readers.
    CallbackDrain* callback_drain{nullptr}; ///< Non-owning; outlives readers.
};

/**
 * @brief DDS listener trampoline; does not take ownership of samples.
 * @param user_ctx Stable SubscribeRouteContext pointer.
 * @param samples Borrowed DDS sample views.
 * @param count Number of views.
 * @return DDS status of forwarding operation.
 * @note Uses CallbackAdmission before touching transport. No heap allocation
 * or blocking operations should be introduced on the listener hot path.
 */
dds::DdsStatus OnDdsSampleAvailable(void* user_ctx,
                                    const dds::SerializedSampleView* samples,
                                    std::size_t count);

/** @brief Owns configured DDS readers for DDS -> gatewayd routing. */
class DdsSubscribeService final {
public:
    /**
     * @brief Create readers from config.dds_to_mwcom_routes.
     * @param config Shared validated configuration.
     * @param domains Precreated DDS domains.
     * @param topics Precreated DDS topics.
     * @param socom_control Shared inbound/control SOCom interface, non-owning.
     * @param transport Shared outbound SOCom interface, non-owning.
     * @param capacity Finalized gateway runtime capacity.
     * @return Initialized subscriber or an error.
     */
    static score::Result<std::unique_ptr<DdsSubscribeService>> Create(
        const config::ParsedConfig& config, DomainMap& domains,
        TopicMap& topics, network::ISocomControl& socom_control,
        network::TransportSender& transport,
        const runtime::RuntimeCapacity& capacity);

    /**
     * @brief Disable native callbacks, wait for all in-flight callbacks,
     * then permit context destruction.
     * @return Error if DDS reader callback quiescence cannot be guaranteed.
     * @warning Never invoke on a DDS callback dispatch thread.
     */
    score::Result<void> StopAndDrain();
    ~DdsSubscribeService() noexcept;
    DdsSubscribeService(const DdsSubscribeService&) = delete;
    DdsSubscribeService& operator=(const DdsSubscribeService&) = delete;

private:
    explicit DdsSubscribeService(network::TransportSender& transport);
    network::TransportSender& transport_;
    CallbackDrain callback_drain_;
    // Reader destruction must precede callback context destruction.
    std::vector<std::unique_ptr<SubscribeRouteContext>> route_contexts_;
    std::vector<std::unique_ptr<dds::IDdsDataReader>> readers_;
};
}  // namespace dds_gateway::ddsd
#endif  // DDS_GATEWAY_DDSD_DDS_SUBSCRIBE_SERVICE_H
