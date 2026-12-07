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
#include "score/dds_gateway/include/ddsd/DdsSubscribeService.h"

#include <cstring>
#include <map>
#include <utility>

#include "score/dds_gateway/include/error/DdsGwError.h"
#include "score/dds_gateway/include/network/GatewayTransport.h"
#include "score/mw/log/logging.h"

namespace dds_gateway::ddsd {



DdsSubscribeService::DdsSubscribeService(network::TransportSender& transport)
    : transport_(transport) {}

DdsSubscribeService::~DdsSubscribeService() noexcept {
    auto res = StopAndDrain();
    if (!res.has_value()) {
        score::mw::log::LogError() << "[ddsd] DdsSubscribeService destructor: StopAndDrain failed: "
                                   << res.error().Message();
        // Prevent destruction of contexts if any reader/callback could not be guaranteed drained,
        // preventing Use-After-Free in still-running callback threads.
        for (auto& ctx : route_contexts_) {
            static_cast<void>(ctx.release());
        }
    }
    readers_.clear();
    route_contexts_.clear();
}

score::Result<std::unique_ptr<DdsSubscribeService>> DdsSubscribeService::Create(
    const config::ParsedConfig& config, DomainMap& domains, TopicMap& topics,
    network::ISocomControl& socom_control,
    network::TransportSender& transport, const runtime::RuntimeCapacity& capacity) {
    auto service = std::unique_ptr<DdsSubscribeService>(new DdsSubscribeService(transport));
    service->readers_.reserve(capacity.dds_to_mwcom_routes);
    service->route_contexts_.reserve(capacity.dds_to_mwcom_routes);

    std::map<service::ServiceKey, std::pair<service::ProviderId, network::ServiceIndex>> service_indices;
    for (const auto& group : config.remote_services) {
        if (!group.expected_provider_id.has_value()) {
            score::mw::log::LogError() << "[ddsd] Missing expected_provider_id for remote service: "
                                       << group.key.service_id << ":" << group.key.instance_id;
            return score::MakeUnexpected(dds::DdsGwError::BadParameter);
        }
        auto result = socom_control.ResolveService(
            config.local_provider_id,
            group.key.service_id,
            group.key.instance_id,
            network::TransportDirection::kDdsToMwcom);
        if (!result.has_value()) {
            score::mw::log::LogError() << "[ddsd] Failed to resolve service index for "
                                       << group.key.service_id << ":" << group.key.instance_id << ": "
                                       << result.error().Message();
            return score::Unexpected{result.error()};
        }
        service_indices.emplace(
            group.key,
            std::make_pair(*group.expected_provider_id, result.value()));
    }

    // One DDS reader and one SHM sink per (configured event, domain).
    for (const auto& route : config.dds_to_mwcom_routes) {
        if (!route.dds_source || route.dds_source->domain_ids.empty())
            continue;
        auto resolved=socom_control.ResolveService(config.local_provider_id, route.service.service_id,
            route.service.instance_id, network::TransportDirection::kDdsToMwcom);
        if (!resolved.has_value()) return score::Unexpected{resolved.error()};
        for (const auto id : route.dds_source->domain_ids) {
            const auto domain_id=static_cast<int32_t>(id);
            auto domain=domains.find(domain_id);
            auto topic=topics.find(TopicKey(domain_id,route.dds_source->topic_name));
            if (domain==domains.end() || topic==topics.end())
                return score::MakeUnexpected(dds::DdsGwError::NotInitialized);
            dds::DataReaderConfig reader_config{};
            reader_config.history.depth=route.queue_depth>0?route.queue_depth:1;
            auto created=domain->second.subscriber->create_datareader(topic->second,reader_config);
            if (!created.has_value()) return score::Unexpected{created.error()};
            auto ctx=std::make_unique<SubscribeRouteContext>();
            ctx->provider_id=config.local_provider_id;
            ctx->service=route.service;
            ctx->event_id=route.event_id;
            ctx->service_index=resolved.value();
            ctx->transport=&transport;
            ctx->callback_drain=&service->callback_drain_;
            ctx->sink=std::make_unique<SocomSampleSink>(transport,resolved.value(),route.event_id);
            auto reader=std::move(created).value();
            auto configured=reader->SetSerializedSampleSink(ctx->sink.get());
            if (!configured.has_value()) return score::Unexpected{configured.error()};
            service->route_contexts_.push_back(std::move(ctx));
            service->readers_.push_back(std::move(reader));
        }
        
        auto it = service_indices.find(route.service);
        if (it == service_indices.end()) {
            score::mw::log::LogError() << "[ddsd] Missing service index for route: "
                                       << route.service.service_id << ":" << route.service.instance_id;
            return score::MakeUnexpected(dds::DdsGwError::BadParameter);
        }

        const auto provider_id = it->second.first;
        const auto service_index = it->second.second;
    }

    return service;
}

score::Result<void> DdsSubscribeService::StopAndDrain() {
    callback_drain_.StopAccepting();

    score::Result<void> first_error{};

    for (auto& reader : readers_) {
        if (!reader) {
            continue;
        }

        auto result = reader->StopCallbacksAndDrain();
        if (!result.has_value() && first_error.has_value()) {
            first_error = result;
        }
    }

    auto drain_res = callback_drain_.WaitForDrain();
    if (!drain_res.has_value() && first_error.has_value()) {
        first_error = drain_res;
    }

    return first_error;
}

} // namespace dds_gateway::ddsd
