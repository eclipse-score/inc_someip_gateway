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
#include "score/dds_gateway/include/gatewayd/GatewayRuntime.h"
#include "score/dds_gateway/include/error/DdsGwError.h"
#include "score/mw/log/logging.h"

namespace dds_gateway {

GatewayRuntime::GatewayRuntime(
    config::ParsedConfig config,
    dds::TypeRegistry types,
    runtime::RuntimeCapacity capacity)
    : config_(std::move(config))
    , types_(std::move(types))
    , capacity_(capacity)
{
}

GatewayRuntime::~GatewayRuntime() noexcept {
    Shutdown();
}

score::Result<std::unique_ptr<GatewayRuntime>>
GatewayRuntime::Create(
    config::ParsedConfig config,
    dds::TypeRegistry types,
    runtime::RuntimeCapacity capacity)
{
    if (config.transport.max_ipc_message_bytes == 0U) {
        return score::MakeUnexpected(::dds::DdsGwError::BadParameter);
    }

    return std::unique_ptr<GatewayRuntime>(
        new GatewayRuntime(std::move(config), std::move(types), capacity));
}

score::Result<void> GatewayRuntime::PrepareRuntimeStorage() {
    // 1. Construct inactive SocomTransport
    auto transport_res = network::SocomTransport::Create(
        network::TransportRole::kGatewayd,
        config_.transport);
    if (!transport_res.has_value()) {
        score::mw::log::LogError() << "[gatewayd] Failed to create SocomTransport: "
                                   << transport_res.error().Message();
        return score::Unexpected(transport_res.error());
    }
    transport_ = std::move(transport_res).value();

    // 2. Prepare storage consuming capacity_
    auto prep_res = transport_->PrepareStorage(config_, types_, capacity_);
    if (!prep_res.has_value() && prep_res.error() != ::dds::DdsGwError::Unsupported) {
        score::mw::log::LogError() << "[gatewayd] Failed to prepare SocomTransport storage: "
                                   << prep_res.error().Message();
        return prep_res;
    }

    // 3. Construct LocalServiceManager with persistent references
    local_ = std::make_unique<service::LocalServiceManager>(
        config_, types_, serializer_, *transport_);

    // 4. Construct RemoteServiceManager
    remote_ = std::make_unique<service::RemoteServiceManager>(
        config_, types_, serializer_);

    // 5. Initialize LocalServiceManager
    auto local_init_res = local_->Initialize();
    if (!local_init_res.has_value() && local_init_res.error() != ::dds::DdsGwError::Unsupported) {
        score::mw::log::LogError() << "[gatewayd] Failed to initialize LocalServiceManager: "
                                   << local_init_res.error().Message();
        return local_init_res;
    }

    // 6. Initialize RemoteServiceManager
    auto remote_init_res = remote_->Initialize(capacity_);
    if (!remote_init_res.has_value()) 
    {
        score::mw::log::LogError() << "[gatewayd] Failed to initialize RemoteServiceManager: "
                                   << remote_init_res.error().Message();
        return remote_init_res;
    }

    return {};
}

void GatewayRuntime::RegisterTransportCallbacks() {
    if (!transport_) {
        return;
    }

    // Register link state transition callbacks
    transport_->SetLinkUpHandler([this]() {
        if (stopping_) {
            return;
        }
        ++connection_epoch_;
        OnDdsdConnected(connection_epoch_);
    });

    transport_->SetLinkDownHandler([this]() {
        if (stopping_) {
            return;
        }
        OnDdsdDisconnected(connection_epoch_);
    });

    // Register remote availability callback
    transport_->SetAvailabilityHandler(
        [this](service::ProviderId /*provider*/,
               service::ServiceKey service,
               bool available) {
            if (stopping_) {
                return;
            }
            if (remote_) {
                auto res = remote_->OnAvailability(service, available, connection_epoch_);
                if (!res.has_value() && res.error() != ::dds::DdsGwError::Unsupported) {
                    score::mw::log::LogWarn() << "[gatewayd] OnAvailability failed for service "
                                              << service.service_id << "/" << service.instance_id
                                              << ": " << res.error().Message();
                }
            }
        });

    // Register incoming DDS message callback
    transport_->SetDataHandler(
        [this](service::ProviderId /*provider*/,
               service::ServiceKey service,
               service::EventId event,
               service::ByteView cdr) {
            if (stopping_) {
                return;
            }
            if (remote_) {
                auto res = remote_->OnData(service, event, cdr, connection_epoch_);
                if (!res.has_value() && res.error() != ::dds::DdsGwError::Unsupported) {
                    score::mw::log::LogError() << "[gatewayd] OnData failed for service "
                                               << service.service_id << "/" << service.instance_id
                                               << ", event " << event << ": " << res.error().Message();
                }
            }
        });
}

void GatewayRuntime::OnDdsdConnected(service::ConnectionEpoch epoch) {
    if (stopping_) {
        return;
    }

    score::mw::log::LogInfo() << "[gatewayd] DDSD peer connected (epoch: " << epoch << ")";
    if (local_) {
        auto res = local_->OnDdsdConnected(epoch);
        if (!res.has_value() && res.error() != ::dds::DdsGwError::Unsupported) {
            score::mw::log::LogWarn() << "[gatewayd] LocalServiceManager OnDdsdConnected failed: "
                                      << res.error().Message();
        }
    }
    if (remote_) {
        remote_->OnDdsdConnected(epoch);
    }
}

void GatewayRuntime::OnDdsdDisconnected(service::ConnectionEpoch epoch) {
    if (stopping_) {
        return;
    }

    score::mw::log::LogWarn() << "[gatewayd] DDSD peer disconnected (epoch: " << epoch << ")";
    if (local_) {
        local_->OnDdsdDisconnected(epoch);
    }
    if (remote_) {
        remote_->OnDdsdDisconnected(epoch);
    }
}

score::Result<void> GatewayRuntime::Start() {
    std::lock_guard<std::mutex> lock(lifecycle_mutex_);

    if (started_ || stopping_) {
        return score::MakeUnexpected(::dds::DdsGwError::PreconditionNotMet);
    }
    
    score::mw::log::LogInfo() << "[gatewayd] Preparing runtime operational storage...";

    // Phase 1: Allocate and initialize all runtime resources.
    auto prep_res = PrepareRuntimeStorage();
    if (!prep_res.has_value()) {
        RollbackStartup();
        return prep_res;
    }

    // Phase 2: Register callback targets before any
    // operation capable of invoking transport callbacks.
    RegisterTransportCallbacks();

    // Phase 3: Discover local mw::com services.
    score::mw::log::LogInfo() 
        << "[gatewayd] Starting local service discovery...";
    
    auto disc_res = local_->StartDiscovery();
    
    if (!disc_res.has_value()) 
    {
        score::mw::log::LogError() 
            << "[gatewayd] Failed to start local discovery: "
            << disc_res.error().Message();
        
        RollbackStartup();
        return disc_res;
    }

    // Phase 4: Activate SOCom communication.
    score::mw::log::LogInfo() << "[gatewayd] Activating SOCom transport communication...";
    auto trans_res = transport_->Start();
    
    if (!trans_res.has_value()) {
        score::mw::log::LogError() 
            << "[gatewayd] Failed to start SocomTransport: "
            << trans_res.error().Message();
        
            RollbackStartup();
        return trans_res;
    }

    // Report successful startup only after all mandatory
    // startup operations have completed successfully.
    started_ = true;
    score::mw::log::LogInfo() << "[gatewayd] GatewayRuntime successfully started!";
    return {};
}

void GatewayRuntime::Shutdown() noexcept {
    std::lock_guard<std::mutex> lock(lifecycle_mutex_);

    if (stopping_) {
        return;
    }
    stopping_ = true;

    if (!started_) {
        RollbackStartup();
        return;
    }

    score::mw::log::LogInfo() << "[gatewayd] Initiating orderly GatewayRuntime shutdown...";

    // 1. Stop SOCom ingress and drain callbacks
    if (transport_) {
        transport_->StopIngressAndDrain();
    }

    // 2. Stop local service discovery and drain callbacks/forwarding
    if (local_) {
        local_->Shutdown();
    }

    // 3. Drain remote delivery and withdraw remote service offers
    if (remote_) {
        remote_->Shutdown();
    }

    // 4. Destroy service managers before TypeRegistry and ParsedConfig
    local_.reset();
    remote_.reset();

    // 5. Release SOCom resources
    if (transport_) {
        transport_->ReleaseResources();
        transport_.reset();
    }

    started_ = false;
    score::mw::log::LogInfo() << "[gatewayd] GatewayRuntime shutdown complete.";
}

void GatewayRuntime::RollbackStartup() noexcept {
    if (transport_) {
        transport_->StopIngressAndDrain();
    }
    if (local_) {
        local_->Shutdown();
        local_.reset();
    }
    if (remote_) {
        remote_->Shutdown();
        remote_.reset();
    }
    if (transport_) {
        transport_->ReleaseResources();
        transport_.reset();
    }
    started_ = false;
}

} // namespace dds_gateway
