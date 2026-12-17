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
#ifndef DDS_GATEWAY_NETWORK_I_SOCOM_CONTROL_H
#define DDS_GATEWAY_NETWORK_I_SOCOM_CONTROL_H

#include "score/dds_gateway/include/types/GatewayTypes.h"
#include "score/dds_gateway/include/runtime/RuntimeCapacity.h"
#include "score/dds_gateway/include/types/TypeRegistry.h"
#include "score/dds_gateway/include/network/TransportConfig.h"
#include "score/dds_gateway/include/network/TransportReceiver.h"
#include "score/result/result.h"

#include <functional>

namespace dds_gateway::config {
// Forward declaration instead of configparser/Config.h: configparser_headers
// already depends on this package (ParsedConfig holds a TransportConfig),
// so including it here would create a Bazel dependency cycle.
struct ParsedConfig;
} // namespace dds_gateway::config

namespace dds_gateway::network {

/**
 * @brief SOCom lifecycle and process-link control interface.
 *
 * GatewayRuntime uses this interface to configure,
 * activate and shut down the transport.
 *
 * INITIALIZATION:
 *
 * 1. Construct the concrete transport.
 * 2. PrepareStorage(config, types, completed_capacity).
 * 3. Register all required callbacks.
 * 4. Start().
 *
 * The transport must not invoke application callbacks
 * before Start() begins.
 *
 * SHUTDOWN:
 *
 * 1. StopIngressAndDrain().
 * 2. Stop and drain dependent gateway operations.
 * 3. ReleaseResources().
 *
 * Dependent gateway objects remain alive until
 * incoming callbacks have drained.
 *
 * This interface does not own the callback targets.
 * GatewayRuntime is responsible for their lifetime.
 */
class ISocomControl {
public:
    /**
     * @brief Observed native IPC connection transition.
     *
     * Used for both link-up and link-down notifications.
     *
     * In the current implementation, notifications are
     * generated only by gatewayd's connection-monitor thread.
     *
     * Duplicate observations of the same connection
     * state are suppressed.
     *
     * Observed transitions are delivered sequentially.
     *
     * A complete disconnect/reconnect between two
     * observations may not be detected.
     *
     * The callback carries no connection epoch.
     * If required, GatewayRuntime maintains the epoch
     * associated with observed connection transitions.
     *
     * DDSD detects the availability and unavailability
     * of individual gatewayd-owned services through
     * SOCom application service callbacks, independently
     * of process-level connection notifications.
     */
    using LinkHandler = std::function<void()>;

    virtual ~ISocomControl() = default;

    ISocomControl(const ISocomControl&) = delete;
    ISocomControl& operator=(
        const ISocomControl&) = delete;

   /**
    * @brief Prepare all configured SOCom service resources.
    *
    * Uses the service groups already built by ConfigParser:
    *
    * - config.local_services for mw::com -> DDS.
    * - config.remote_services for DDS -> mw::com.
    *
    * For each service:
    * - Resolve configured event types from TypeRegistry.
    * - Calculate the maximum CDR payload size.
    * - Calculate shared-memory slot size and count.
    * - Assign a stable ServiceIndex.
    * - Create the required SOCom connector.
    *
    * All resources are created before Start().
    * No service-group reconstruction is performed.
    *
    * @param config Parsed configuration containing service groups.
    * @param types Compiled datatype registry.
    * @param capacity Validated runtime capacity limits.
    *
    * @return Success or an initialization error.
    */
    // TODO: ddsd cannot call PrepareStorage(): config::ParsedConfig and
    // runtime::RuntimeCapacity are gatewayd types, and ddsd has its own
    // dds::config::ParsedConfig (routes). Decide how ddsd builds its resources.
    virtual score::Result<void> PrepareStorage(
        const config::ParsedConfig& config,
        const dds::TypeRegistry& types,
        const runtime::RuntimeCapacity& capacity) = 0;

    /**
     * @brief Resolve a configured service to its transport index.
     *
     * This method is called during initialization, after
     * PrepareStorage() has populated the resource table.
     *
     * The result must be retained by the caller.
     *
     * @param provider Provider identifier.
     * @param service_id Service identifier.
     * @param instance Instance identifier.
     * @param direction Logical communication direction.
     *
     * @return Stable ServiceIndex or an unknown-service error.
     *
     * @pre The resource table has been prepared.
     * @pre No resource release is in progress.
     *
     * @note An initialization-time linear scan is acceptable.
     * @note Do not invoke this method for every event.
     */
    virtual score::Result<ServiceIndex> ResolveService(
        service::ProviderId provider,
        service::ServiceId service_id,
        service::InstanceId instance,
        TransportDirection direction) const noexcept = 0;

    /**
     * @brief Register the native IPC link-down handler.
     *
     * @note Used by gatewayd only.
     * @pre Must be registered before Start().
     */
    // TODO: make SetLinkDownHandler() and SetLinkUpHandler() noexcept, like the
    // TransportReceiver handler setters.
    virtual void SetLinkDownHandler(
        LinkHandler handler) = 0;

    /**
     * @brief Register the native IPC link-up handler.
     *
     * @note Used by gatewayd only.
     * @pre Must be registered before Start().
     */
    virtual void SetLinkUpHandler(
        LinkHandler handler) = 0;

    /**
     * @brief Activate the prepared transport.
     *
     * PRECONDITIONS:
     *
     * - PrepareStorage() succeeded.
     * - Required callbacks are registered.
     * - Dependent gateway managers are initialized.
     *
     * Activates the existing SOCom binding and
     * starts connection management.
     *
     * May return successfully while DDSD is absent.
     *
     * Must not allocate new configured connector
     * identities.
     */
    virtual score::Result<void> Start() = 0;

    /**
     * @brief Prevent new incoming callbacks and
     * wait for admitted callbacks to complete.
     *
     * RESPONSIBILITIES:
     *
     * - Close callback admission.
     * - Disable or detach incoming callback sources.
     * - Wait for already admitted callbacks.
     * - Prevent further invocation of registered
     *   application handlers.
     *
     * Does not release resources required for
     * orderly outgoing gateway shutdown.
     *
     * Must be called outside a callback that
     * this operation needs to drain.
     *
     * Must be safe to call more than once.
     */
    virtual void StopIngressAndDrain()
        noexcept = 0;

    /**
     * @brief Release transport-owned resources.
     *
     * PRECONDITIONS:
     *
     *
     * - Incoming callbacks have drained.
     * - Dependent gateway components cannot start
     *   any new outgoing transport operation.
     * - All outstanding TransportSample objects have
     *   been published or destroyed.
     * - No service can start another Allocate() operation.
     *
     * RESPONSIBILITIES:
     *
     * - Block new outgoing operations.
     * - Drain admitted outgoing operations.
     * - Destroy the IPC binding.
     * - Release shared-memory managers.
     * - Release the SOCom runtime.
     *
     * Must be safe to call after partial preparation
     * and safe to call more than once.
     */
    virtual void ReleaseResources()
        noexcept = 0;

    /**
     * @brief Complete standalone transport shutdown.
     *
     * Equivalent to:
     *
     *   StopIngressAndDrain();
     *   ReleaseResources();
     *
     * Caller must ensure no dependent component
     * can initiate another outgoing operation.
     */
    virtual void StopAndDrain()
        noexcept = 0;

protected:
    ISocomControl() = default;
};

} // namespace dds_gateway::network
#endif
