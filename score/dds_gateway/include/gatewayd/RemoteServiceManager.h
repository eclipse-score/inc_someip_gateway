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
#ifndef DDS_GATEWAY_REMOTE_SERVICE_MANAGER_H
#define DDS_GATEWAY_REMOTE_SERVICE_MANAGER_H
#include "score/dds_gateway/include/gatewayd/RemoteServiceInstance.h"
#include "score/dds_gateway/include/runtime/RuntimeCapacity.h"
#include <map>
#include <memory>
#include <mutex>

namespace dds_gateway::service
{

/**
 * @brief Manage DDS-backed mw::com skeletons.
 *
 * All configured services and events are constructed during Initialize().
 * DDSD availability controls Offer/StopOffer. Routing uses ServiceKey
 * (ServiceId and InstanceId) followed by EventId; ProviderId is ignored.
 * No service or event is inserted during runtime. Middleware-internal
 * allocations remain permitted for the current integration.
 * @note Initialize before registering ingress; stop and drain ingress before destruction.
 */
class RemoteServiceManager final
{
  public:
    /**
     * @brief Retain initialization dependencies.
     * @param config Parsed route configuration.
     * @param types Compiled datatype registry.
     * @param serializer CDR serializer/deserializer.
     * @pre All dependencies outlive this manager.
     */
    RemoteServiceManager(const config::ParsedConfig &config, const dds::TypeRegistry &types,
                         const dds::DynamicSerializer &serializer);
    /**
     * @brief Shut down and destroy retained services.
     * @pre Transport callbacks have stopped and drained.
     */
    ~RemoteServiceManager() noexcept;
    RemoteServiceManager(const RemoteServiceManager &) = delete;
    RemoteServiceManager &operator=(const RemoteServiceManager &) = delete;
    /**
     * @brief Construct every configured remote service without offering it.
     * Validate capacities and optional native metadata; delegate skeleton creation.
     * Publish the registry only after all services are prepared successfully.
     * @param capacity Maximum configured remote services and events.
     * @return Success or configuration, capacity or middleware error.
     * @pre Called during initialization before transport callbacks.
     */
    score::Result<void> Initialize(const runtime::RuntimeCapacity &capacity);
    /**
     * @brief Apply DDSD service availability.
     * AVAILABLE directly offers the retained skeleton.
     * UNAVAILABLE immediately closes admission and requires withdrawal after
     * all admitted deliveries complete. A later offer cannot cancel withdrawal.
     * @param service Configured service and instance identity.
     * @param available True for Offer, false for StopOffer.
     * @param epoch Compatibility parameter; not validated in this implementation.
     * @return Success or lookup, lifecycle or middleware error.
     * @note May block while admitted deliveries drain.
     */
    score::Result<void> OnAvailability(ServiceKey service, bool available, ConnectionEpoch epoch);
    /**
     * @brief Forward incoming DDS CDR synchronously into native skeleton SHM.
     * Reject unknown routes and closed admission. No intermediate buffer or queue.
     * @param service Configured service and instance identity.
     * @param event Configured event identifier.
     * @param payload Borrowed CDR bytes, valid until this call returns.
     * @param epoch Compatibility parameter; not validated.
     * @return Success or admission, lookup, decoding or publication error.
     * @pre Registry initialization completed; transport ingress is not destroyed concurrently.
     */
    score::Result<void> OnData(ServiceKey service, EventId event, ByteView payload,
                               ConnectionEpoch epoch);
    /**
     * @brief Handle connection notification without restoring old offers.
     * Fresh SOCom availability notifications drive reoffering.
     * @param epoch Compatibility parameter; unused.
     */
    void OnDdsdConnected(ConnectionEpoch epoch) noexcept;
    /**
     * @brief Close admission for all services, drain and withdraw their offers.
     * Retain configured skeletons for subsequent availability notifications.
     * @param epoch Compatibility parameter; unused.
     * @note May block; withdrawal results are currently not propagated.
     */
    void OnDdsdDisconnected(ConnectionEpoch epoch) noexcept;
    /**
     * @brief Permanently close admission, drain and withdraw all services.
     * Registry and skeleton objects remain until manager destruction.
     * @pre Caller has stopped and drained transport callbacks.
     */
    void Shutdown() noexcept;

  private:
    /**
     * @brief Close admission for every service.
     * @pre Caller holds registry_mutex_. Does not wait for deliveries.
     */
    void CloseAllDelivery() noexcept;

    /// Borrowed parsed configuration.
    const config::ParsedConfig &config_;

    /// Borrowed compiled datatype registry.
    const dds::TypeRegistry &types_;

    /// Borrowed serializer.
    const dds::DynamicSerializer &serializer_;

    /**
     * @brief Registry of configured remote service instances.
     *
     * Populated during initialization and structurally
     * immutable after initialization completes.
     *
     * Runtime data callbacks perform read-only lookups
     * without acquiring registry_mutex_.
     *
     * Service lifecycle and delivery admission are
     * synchronized by each RemoteServiceInstance.
     *
     * @note GatewayRuntime must close transport callback
     * admission and drain all admitted callbacks before
     * destroying this manager.
     *
     * @see GatewayRuntime::Shutdown()
     * @see SocomTransport::StopIngressAndDrain()
     */
std::map<
    ServiceKey,
    std::unique_ptr<RemoteServiceInstance>> registry_;

    /// Serializes lifecycle operations across services; data callbacks never acquire it.
    std::mutex registry_mutex_;

    /// Permanent shutdown flag.
    bool stopping_{false};

    /// True after successful transactional initialization.
    bool initialized_{false};
};
} // namespace dds_gateway::service
#endif
