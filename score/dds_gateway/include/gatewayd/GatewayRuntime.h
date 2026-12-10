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
#ifndef DDS_GATEWAY_GATEWAYD_GATEWAY_RUNTIME_H
#define DDS_GATEWAY_GATEWAYD_GATEWAY_RUNTIME_H

#include "score/dds_gateway/include/configparser/Config.h"
#include "score/dds_gateway/include/runtime/RuntimeCapacity.h"

#include "score/dds_gateway/include/gatewayd/serialization/DynamicSerializer.h"
#include "score/dds_gateway/include/types/TypeRegistry.h"

#include "score/dds_gateway/include/network/SocomTransport.h"

#include "score/dds_gateway/include/gatewayd/LocalServiceManager.h"
#include "score/dds_gateway/include/gatewayd/RemoteServiceManager.h"

#include "score/result/result.h"

#include <atomic>
#include <memory>
#include <mutex>

namespace dds_gateway {

/**
 * @brief Own the prepared configuration and run gatewayd.
 *
 * The parser and datatype builder have already
 * completed RuntimeCapacity before Create().
 *
 * No global XCDR encoding exists.
 *
 * serializer_ selects encoding from the IDataType
 * supplied by each event context.
 *
 * OWNERSHIP:
 *
 * GatewayRuntime owns:
 *
 * - ParsedConfig
 * - TypeRegistry
 * - DynamicSerializer
 * - RuntimeCapacity
 * - SocomTransport
 * - LocalServiceManager
 * - RemoteServiceManager
 *
 * The configuration and datatype registry outlive
 * both service managers.
 */
class GatewayRuntime final {
public:
    /**
     * @brief Take ownership of prepared startup inputs.
     *
     * Preconditions:
     *
     * - ConfigParser succeeded.
     * - BuildTypeRegistry succeeded.
     * - All capacity fields are finalized.
     *
     * Does not start middleware callbacks.
     */
    static score::Result<
        std::unique_ptr<GatewayRuntime>>
    Create(
        config::ParsedConfig config,
        dds::TypeRegistry types,
        runtime::RuntimeCapacity capacity);

    ~GatewayRuntime() noexcept;

    GatewayRuntime(
        const GatewayRuntime&) = delete;

    GatewayRuntime& operator=(
        const GatewayRuntime&) = delete;

    /**
     * @brief Prepare operational storage and
     * start gatewayd.
     *
     * Sequence:
     *
     * 1. Construct inactive SocomTransport.
     *
     * 2. Call:
     *
     *      transport_->PrepareStorage(config_, types_, capacity_);
     *
     * 3. Construct LocalServiceManager with
     *    persistent references to config_, types_,
     *    serializer_ and transport_.
     *
     * 4. Construct RemoteServiceManager.
     *
     * 5. Call:
     *
     *      local_->Initialize();
     *
     *    LocalServiceManager derives its registry
     *    and snapshot identities from config_.
     *
     * 6. Initialize RemoteServiceManager using
     *    its existing capacity contract.
     *
     * 7. Register direct SOCom callbacks.
     *
     * 8. Start local service discovery.
     *
     *    Initial proxy creation occurs synchronously
     *    inside the discovery callback.
     *
     * 9. Activate SOCom using:
     *
     *      transport_->Start();
     *
     * No capacity calculation or datatype
     * compilation occurs here.
     *
     * Roll back partially initialized resources
     * if any step fails.
     */
    score::Result<void> Start();

    /**
     * @brief Synchronous orderly shutdown.
     *
     * Required sequence:
     *
     * 1. Prevent new runtime operations.
     *
     * 2. Stop SOCom ingress and drain its callbacks.
     *
     * 3. Stop local service discovery and drain
     *    its callbacks.
     *
     * 4. Disable and drain local forwarding.
     *
     * 5. Drain remote delivery and withdraw
     *    remote service offers.
     *
     * 6. Destroy service managers.
     *
     * 7. Release SOCom resources.
     *
     * Managers must be destroyed before
     * TypeRegistry and ParsedConfig.
     */
    void Shutdown() noexcept;

    const runtime::RuntimeCapacity&
    Capacity() const noexcept
    {
        return capacity_;
    }

private:
    GatewayRuntime(
        config::ParsedConfig config,
        dds::TypeRegistry types,
        runtime::RuntimeCapacity capacity);

    /**
     * @brief Construct and initialize components
     * that own operational storage.
     *
     * SocomTransport consumes capacity_.
     *
     * LocalServiceManager uses its existing
     * reference to config_.
     *
     * The remote manager retains its own
     * initialization contract.
     */
    score::Result<void> PrepareRuntimeStorage();

    /**
     * @brief Install direct SOCom callbacks.
     *
     * Must execute after both managers have
     * initialized and before transport_->Start().
     */
    void RegisterTransportCallbacks();

    void OnDdsdConnected(
        service::ConnectionEpoch epoch);

    void OnDdsdDisconnected(
        service::ConnectionEpoch epoch);

    void RollbackStartup() noexcept;

    // Declared first so these outlive both managers.

    config::ParsedConfig config_;

    dds::TypeRegistry types_;

    dds::DynamicSerializer serializer_{};

    const runtime::RuntimeCapacity capacity_;

    // Managers must be destroyed before transport.

    std::unique_ptr<network::SocomTransport>
        transport_;

    std::unique_ptr<service::LocalServiceManager>
        local_;

    std::unique_ptr<service::RemoteServiceManager>
        remote_;

    std::mutex lifecycle_mutex_;

    std::atomic<bool> stopping_{false};

    bool started_{false};

    // TODO(SOCOM): Remove connection_epoch_ once the transport interface is simplified.
    
    std::atomic<service::ConnectionEpoch> connection_epoch_{0};
};

} // namespace dds_gateway

#endif // DDS_GATEWAY_GATEWAYD_GATEWAY_RUNTIME_H
