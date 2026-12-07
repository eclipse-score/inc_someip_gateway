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
#include "score/dds_gateway/include/gatewayd/RemoteServiceManager.h"
#include "score/dds_gateway/include/error/DdsGwError.h"
#include "score/mw/log/logging.h"
#include <set>
#include <utility>

namespace dds_gateway::service
{

using Error = ::dds::DdsGwError;

RemoteServiceManager::RemoteServiceManager(const config::ParsedConfig &config,
                                           const dds::TypeRegistry &types,
                                           const dds::DynamicSerializer &serializer)
    : config_(config), types_(types), serializer_(serializer)
{
}

RemoteServiceManager::~RemoteServiceManager() noexcept
{
    Shutdown();
}

score::Result<void> RemoteServiceManager::Initialize(const runtime::RuntimeCapacity &capacity)
{
    if (initialized_ || stopping_)
    {
        return score::MakeUnexpected(Error::PreconditionNotMet);
    }

    if (config_.remote_services.size() > capacity.remote_services)
    {
        return score::MakeUnexpected(Error::OutOfResources);
    }

    // Build transactionally; no partial registry is published on error.
    std::map<ServiceKey, std::unique_ptr<RemoteServiceInstance>> prepared;

    // Validate optional legacy metadata once per configured datatype, not per event.
    for (const auto &meta : config_.type_sizing)
    {
        const auto *type = types_.Find(meta.data_type_id);

        if (!type)
        {
            return score::MakeUnexpected(Error::DynamicTypeNotFound);
        }

        if (meta.native_meta.size != type->SizeBounds().native_bytes ||
            meta.native_meta.alignment != type->Alignment())
        {
            return score::MakeUnexpected(Error::ConfigurationMismatch);
        }
    }

    std::set<std::string> specifiers;
    std::size_t remaining = capacity.remote_events;

    for (const auto &group : config_.remote_services)
    {
        if (group.events.size() > remaining)
        {
            return score::MakeUnexpected(Error::OutOfResources);
        }
        remaining -= group.events.size();

        if (group.events.empty() || !specifiers.insert(group.instance_specifier).second ||
            prepared.find(group.key) != prepared.end())
        {
            return score::MakeUnexpected(Error::DuplicateServiceConfiguration);
        }

        auto instance = RemoteServiceInstance::Create(group, types_, serializer_);

        if (!instance.has_value())
        {
            return score::Unexpected(instance.error());
        }
        prepared.emplace(group.key, std::move(instance).value());
    }
    registry_.swap(prepared);
    initialized_ = true;

    return {};
}

score::Result<void> RemoteServiceManager::OnAvailability(ServiceKey service, bool available,
                                                         ConnectionEpoch)
{
    // TODO: Replace global lifecycle serialization with
    // service-local lifecycle admission where possible.
    //
    // The registry is immutable after initialization.
    // Holding registry_mutex_ across middleware lifecycle
    // operations may block unrelated remote services.
    //
    // Preserve ordering against disconnect and shutdown,
    // and verify native SOCom and LoLa lock ordering.
    // Serialize lifecycle notifications with disconnect and shutdown.
    // Data callbacks never acquire this mutex.
    std::lock_guard<std::mutex> lock(registry_mutex_);

    if (!initialized_ || stopping_)
    {
        return score::MakeUnexpected(Error::PreconditionNotMet);
    }

    const auto it = registry_.find(service);

    if (it == registry_.end())
    {
        return score::MakeUnexpected(Error::BadParameter);
    }

    if (available)
    {
        return it->second->Offer();
    }

    it->second->StopOffer();
    return {};
}

score::Result<void> RemoteServiceManager::OnData(ServiceKey service, EventId event,
                                                 ByteView payload, ConnectionEpoch)
{
    // Registry is published before ingress starts and destroyed only after ingress drains.
    // No global mutex is needed for immutable lookup; admission is service-local.
    const auto &registry = registry_;
    const auto it = registry.find(service);

    if (it == registry.end())
    {
        return score::MakeUnexpected(Error::BadParameter);
    }

    return it->second->ForwardEvent(event, payload);
}

void RemoteServiceManager::OnDdsdConnected(ConnectionEpoch) noexcept
{
    // SOCom availability is authoritative. Never restore old offers on link-up.
}

void RemoteServiceManager::CloseAllDelivery() noexcept
{
    for (auto &item : registry_)
    {
        item.second->CloseDelivery();
    }
}

void RemoteServiceManager::OnDdsdDisconnected(ConnectionEpoch) noexcept
{
    std::lock_guard<std::mutex> lock(registry_mutex_);

    if (stopping_ || !initialized_)
    {
        return;
    }

    score::mw::log::LogInfo() << "[remote] DDSD disconnected; withdrawing services";
    
    CloseAllDelivery();

    for (auto &item : registry_)
    {
        item.second->StopOffer();
    }
}

void RemoteServiceManager::Shutdown() noexcept
{
    {
        std::lock_guard<std::mutex> lock(registry_mutex_);

        if (stopping_)
        {
            return;
        }

        stopping_ = true;
        CloseAllDelivery();
    }

    for (auto &item : registry_)
    {
        item.second->Shutdown();
    }

    // Registry remains alive until manager destruction; runtime has drained ingress.
}
} // namespace dds_gateway::service
