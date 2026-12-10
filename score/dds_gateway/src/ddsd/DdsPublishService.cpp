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
#include "score/dds_gateway/include/ddsd/DdsPublishService.h"

#include "score/dds_gateway/include/error/DdsGwError.h"
#include "score/mw/log/logging.h"

namespace dds_gateway::ddsd {

DdsPublishService::~DdsPublishService() noexcept = default;

score::Result<std::unique_ptr<DdsPublishService>> DdsPublishService::Create(
    const config::ParsedConfig& config, DomainMap& domains, TopicMap& topics,
    const runtime::RuntimeCapacity& capacity) {
    auto service = std::unique_ptr<DdsPublishService>(new DdsPublishService());
    service->routes_.reserve(capacity.mwcom_to_dds_routes);

    for (std::size_t route_index = 0; route_index < config.mwcom_to_dds_routes.size(); ++route_index) {
        const auto& route = config.mwcom_to_dds_routes[route_index];
        if (!route.dds_dest.has_value()) {
            continue;
        }
        WriterRoute writer_route{};
        writer_route.provider = service::ProviderKey{config.local_provider_id, route.service};
        writer_route.event_id = route.event_id; 
        writer_route.route_index = static_cast<service::RouteIndex>(route_index);

        for (uint32_t domain_id : route.dds_dest->domain_ids) {
            const auto key = TopicKey(domain_id, route.dds_dest->topic_name);
            auto topic_it = topics.find(key);
            if (topic_it == topics.end()) {
                continue;
            }
            auto domain_it = domains.find(domain_id);
            if (domain_it == domains.end() || !domain_it->second.publisher) {
                continue;
            }
            auto writer_result = domain_it->second.publisher->create_datawriter(
                topic_it->second, dds::DataWriterConfig{});
            if (!writer_result.has_value()) {
                score::mw::log::LogDebug() << "[ddsd] create_datawriter failed for service_id="
                                           << route.service.service_id
                                           << " instance_id=" << route.service.instance_id
                                           << " event_id=" << route.event_id
                                           << " domain_id=" << domain_id
                                           << " (topic=" << key << "): "
                                           << writer_result.error().Message();
                // TODO: Define future strategy in case of datawriter creation failure
                //       (e.g., abort service creation vs partial fanout across available domains).
                continue;
            }
            writer_route.writers.push_back(std::move(writer_result).value());
        }
        service->routes_.push_back(std::move(writer_route));
    }

    return service;
}

void DdsPublishService::OnGatewayMessage(service::ProviderId provider,
                                        service::ServiceKey service_key,
                                        service::EventId event_id,
                                        service::ByteView payload) {
    CallbackAdmission admission(callback_drain_);
    if (!admission) {
        return;
    }
    if (payload.data == nullptr || payload.size < 4U) {
        return;
    }
    score::mw::log::LogInfo() << "[ddsd] Received data from gatewayd for service_id="
                              << service_key.service_id
                              << ", instance_id=" << service_key.instance_id
                              << ", event_id=" << event_id
                              << ", payload_size=" << payload.size;
   
    const service::ProviderKey incoming_provider{provider, service_key};
    // TODO: Improve performance by removing this linear lookup on routes_
    //       by building an immutable lookup table (e.g., keyed by ProviderKey + EventId).
    for (const auto& route : routes_) {
        if (route.provider == incoming_provider && route.event_id == event_id) {
            for (const auto& writer : route.writers) {
                if (writer) {
                    const auto status = writer->write_cdr(payload.data, payload.size);
                    if (status != dds::DdsStatus::Ok) {
                        score::mw::log::LogError() << "[ddsd] write_cdr failed for route_index="
                                                   << route.route_index
                                                   << " (service_id=" << service_key.service_id
                                                   << ", instance_id=" << service_key.instance_id
                                                   << ", event_id=" << event_id
                                                   << ", status=" << static_cast<int>(status) << ")";
                        // TODO: Define a clear strategy for what to do in case write fails
                        //       (e.g., retry, drop, notify sender via SOCom, or update service health metrics).
                    } else {
                        score::mw::log::LogInfo() << "[ddsd] Published data to topic for route_index="
                                                  << route.route_index
                                                  << " (service_id=" << service_key.service_id
                                                  << ", instance_id=" << service_key.instance_id
                                                  << ", event_id=" << event_id << ")";
                    }
                }
            }
        }
    }
}

score::Result<void> DdsPublishService::StopAndDrain() noexcept {
    callback_drain_.StopAccepting();
    return callback_drain_.WaitForDrain();
}

} // namespace dds_gateway::ddsd
