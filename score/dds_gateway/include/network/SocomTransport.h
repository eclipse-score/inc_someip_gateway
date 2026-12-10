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
#ifndef DDS_GATEWAY_NETWORK_SOCOM_TRANSPORT_H
#define DDS_GATEWAY_NETWORK_SOCOM_TRANSPORT_H

#include "score/dds_gateway/include/network/ISocomControl.h"
#include "score/dds_gateway/include/network/IAvailabilitySender.h"
#include "score/dds_gateway/include/network/TransportSender.h"
#include "score/dds_gateway/include/network/TransportReceiver.h"
#include "score/dds_gateway/include/network/TransportConfig.h"
#include "score/dds_gateway/include/types/GatewayTypes.h"
#include "score/dds_gateway/include/network/GatewayTransport.h"
#include <functional>

#include "score/result/result.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <utility>
#include <thread>
#include <vector>

namespace dds_gateway::config {
// Forward declaration, see ISocomControl.h (avoids a Bazel dependency cycle).
struct ServiceGroup;
} // namespace dds_gateway::config

namespace dds_gateway::network {

/**
 * @brief Concrete SOCom transport between gatewayd
 * and DDSD.
 *
 * Implements:
 *
 * - ISocomControl:
 *     lifecycle and process-link control.
 *
 * - IAvailabilitySender: outgoing service availability.
 *
 * - TransportSender: outgoing serialized CDR.
 *     
 *  - TransportReceiver: incoming CDR and service availability.
 *
 * The transport is independent of XCDR representation.
 * Serialization is performed by the caller using
 * its event's compiled IDataType.
 */
class SocomTransport final
    : public ISocomControl,
      public IAvailabilitySender,
      public TransportSender, 
       public TransportReceiver {
public:
    /**
     * These are aliases, not new callback definitions.
     */
    using AvailabilityHandler =
        TransportReceiver::AvailabilityHandler;

    using DataHandler  =
        TransportReceiver::DataHandler;

    using LinkHandler =
        ISocomControl::LinkHandler;

    /**
     * @brief Construct an inactive transport.
     *
     * Validates and retains TransportConfig.
     *
     * Does not activate SOCom or invoke callbacks.
     */
    static score::Result<
        std::unique_ptr<SocomTransport>>
    Create(
        TransportRole role,
        const TransportConfig& config);

    ~SocomTransport() noexcept override;

    SocomTransport(const SocomTransport&) = delete;

    SocomTransport& operator=(
        const SocomTransport&) = delete;

    /**
     * @brief Prepare all configured per-service SOCom resources.
     *
     * Resolves event datatypes from TypeRegistry and calculates
     * the required SHM size for each configured service instance.
     *
     * All SHM resources and connector identities are created
     * during initialization.
     *
     * @param config Parsed service and route configuration.
     * @param types Compiled datatype registry.
     * @param capacity Validated runtime capacity limits.
     *
     * @return Success or an initialization error.
     */
    score::Result<void> PrepareStorage(
        const config::ParsedConfig& config,
        const dds::TypeRegistry& types,
        const runtime::RuntimeCapacity& capacity) override;

    /**
     * @brief Resolve service identity to a transport index.
     */
    score::Result<ServiceIndex> ResolveService(
        service::ProviderId provider,
        service::ServiceId service_id,
        service::InstanceId instance,
        TransportDirection direction) const noexcept override;

    /**
     * @brief Register callback handlers.
     *
     * Registration is permitted before Start().
     *
     * All required handlers must be registered
     * before communication is activated.
     */
    void SetAvailabilityHandler(
        AvailabilityHandler handler) noexcept override;

    void SetDataHandler(
        DataHandler handler) noexcept override;

    void SetLinkDownHandler(
        LinkHandler handler) override;

    void SetLinkUpHandler(
        LinkHandler handler) override;

    /**
     * @brief Activate the prepared transport.
     *
     * Preconditions:
     *
     * - PrepareStorage() succeeded.
     * - Required callbacks are registered.
     *
     * May return while DDSD is disconnected.
     */
    score::Result<void> Start() override;

    /**
     * @brief Close ingress admission and drain
     * all admitted callbacks.
     *
     * Does not destroy outgoing resources.
     */
    void StopIngressAndDrain()
        noexcept override;

    /**
     * @brief Drain outgoing operations and destroy
     * transport-owned resources.
     *
     * Requires ingress to have stopped and dependent
     * gateway components to have stopped sending.
     */
    void ReleaseResources()
        noexcept override;

    /**
     * @brief Execute both shutdown phases.
     */
    void StopAndDrain()
        noexcept override;

    /**
     * @brief Publish the availability of one
     * configured service.
     *
     * No connector is created dynamically.
     */
    score::Result<void> SendAvailability(
        ServiceIndex service_index,
        bool available) override;

    /**
     * @brief Allocate a writable SOCom payload for an event.
     *
     * The caller serializes CDR directly into the returned
     * SOCom allocation after the native MessageHeader.
     *
     * @pre The selected outgoing server is enabled.
     * @pre The event belongs to the selected service.
     */
    [[nodiscard]]
    score::Result<Sample> Allocate(
        ServiceIndex service_index,
        service::EventId event) noexcept override;

    /**
     * @brief Publish an already serialized SOCom payload.
     *
     * The caller has written CDR directly into the
     * Writable_payload returned by Allocate().
     *
     * The transport validates the route and CDR length,
     * writes the native MessageHeader, shrinks the payload
     * to its used size, and publishes the event.
     *
     * @pre The route matches the original Allocate() call.
    * @pre The outgoing server remains enabled.
     */
    // TODO: v2 has no route parameter; "route" here means the service and event
    // of the Allocate() call (see TransportSender.h).
    score::Result<void> SendSample(
        ServiceIndex service_index,
        service::EventId event,
        Sample&& sample,
        std::size_t cdr_bytes) noexcept override;

    /**
     * @brief Return the maximum usable CDR payload capacity
     *        for a configured outgoing service instance.
     *
     * @return Configured capacity or an error if the service
     *         has no outgoing resource.
     */
    score::Result<std::size_t> MaxPayloadBytes(
        ServiceIndex service_index) const noexcept override;

    /**
     * @brief Whether the peer data path is ready.
     */
    bool IsReady()
        const noexcept override;

private:
    SocomTransport(
        TransportRole role,
        TransportConfig config);

    struct Impl;

    /**
     * @brief Validate TransportConfig before
     * constructing SOCom resources.
     */
    score::Result<void>
    ValidateConfiguration() const;

    score::Result<void> CreateRuntime();

    score::Result<void> CreateBinding();

    // TODO: these names come from the old model (shared data connector plus
    // zero-event SD connectors). v2 has one connector per service, and the link
    // up/down handlers need a control connector pair, which is not declared yet.
    score::Result<void> CreateDataConnectors();

    score::Result<void>
    CreateDiscoveryConnectors();

    /**
     * @brief Activate the prepared binding.
     */
    score::Result<void> ActivateBinding();

    /**
     * @brief Roll back a failed preparation
     * or activation attempt.
     *
     * Must prevent callback admission before
     * releasing resources.
     */
    void RollbackStartup() noexcept;

    /**
     * @brief Restore incoming subscription after
     * an accepted reconnection.
     */
    void ResubscribeIfNeeded() noexcept;

    /**
     * @brief Reevaluate peer connection readiness.
     */
    void ReevaluateReadiness() noexcept;

    /**
     * @brief Prepare one configured service resource.
     *
     * Uses the ServiceGroup already built by ConfigParser.
     *
     * For each event:
     * - Resolve its compiled IDataType using TypeRegistry::Find().
     * - Obtain its maximum CDR size using
     *   IDataType::DefaultSerializedSize().
     *
     * The maximum across all events determines the service's
     * required CDR payload capacity.
     *
     * Creates one ServiceResource containing:
     * - Provider/service/instance identity.
     * - Communication direction.
     * - Maximum CDR payload size.
     * - SOCom slot size and slot count.
     * - Shared-memory identifier.
     *
     * Does not create a GenericProxy or GenericSkeleton.
     * Does not start communication.
     *
     * @pre Called only during PrepareStorage().
     * @pre TypeRegistry has been fully built.
     */
    // TODO: for remote services the key's provider id must be gatewayd's own id:
    // ddsd builds both key lists with config.ipc.gatewayd_provider_id. Another id
    // gives different connector names, and the services never connect.
    score::Result<void> PrepareServiceResource(
        const config::ServiceGroup& group,
        TransportDirection direction,
        service::ProviderId provider_id,
        const dds::TypeRegistry& types,
        const runtime::RuntimeCapacity& capacity); 
    
    /**
     * @brief Incoming CDR callback from SOCom.
     *
     * Acquire callback admission.
     *
     * Copy the registered handler while holding
     * callback_mutex_, then release the mutex
     * before invoking it.
     *
     * The incoming ByteView is borrowed.
     */
    // TODO: take the connector's ServiceIndex instead of ids (also in
    // OnAvailabilityIpc). The callback knows its index, so the message can be
    // checked against resources[index].key without a search (TransportReceiver rule).
    void OnDdsDataIpc(
        service::ProviderId provider,
        service::ServiceKey service,
        service::EventId event,
        service::ByteView payload);

    /**
     * @brief Incoming remote service availability.
     *
     * Validate the connector identity.
     *
     * Never invoke availability_handler_
     * while holding sd_mutex_.
     */
    void OnAvailabilityIpc(
        SdKey key,
        bool available);

    /**
     * @brief Reports an observed native IPC connection transition.
     *
     * Called only by the gatewayd connection-monitor thread.
     *
     * Duplicate observations of the same connection state
     * are suppressed.
     *
     * @note The native binding exposes a boolean state.
     *       A complete disconnect/reconnect occurring between
     *       two observations may not be detected.
    */
    void OnDdsdDisconnected();

    void OnDdsdConnected();

    /**
     * @brief Admit one incoming callback.
     *
     * Returns false once ingress shutdown begins.
     */
    bool TryEnterCallback() noexcept;

    /**
     * @brief Release one admitted callback.
     *
     * Wake StopIngressAndDrain() when the final
     * callback completes.
     */
    void LeaveCallback() noexcept;

    /**
     * @brief Admit one outgoing publication.
     *
     * Returns false after outgoing shutdown begins.
     */
    bool TryEnterSend() noexcept;

    /**
     * @brief Release one admitted publication.
     */
    void LeaveSend() noexcept;

    /**
     * @brief Register a successfully allocated sample.
     *
     * Must be called while the Allocate() operation
     * still owns send admission.
     */
    void RegisterOutstandingSample() noexcept;

    /**
     * @brief Release a sample's transport lifetime lease.
     *
     * Called only after destruction of its SOCom payload.
     */
    void ReleaseOutstandingSample() noexcept;

    /**
     * @brief Static trampoline used by TransportSample.
     */
    static void ReleaseSampleLease(
        void* context) noexcept;

    /**
     * @brief Starts native IPC connection monitoring.
     *
     * Only gatewayd owns an IPC binding client.
     *
     * Called once during successful transport startup,
     * after native binding activation.
     */
    score::Result<void> StartConnectionMonitor();

    /**
     * @brief Stops and joins the connection monitor.
     *
     * Called by the lifecycle owner before destroying
     * the IPC binding client.
     *
     * Must not be called from the monitor thread itself.
    */
    void StopConnectionMonitor() noexcept;

    /**
     * @brief Observes native IPC connection state.
     *
     * Connection notifications are dispatched from this
     * thread instead of SOCom service callbacks.
    */
    void ConnectionMonitorLoop() noexcept;

    /**
     * @brief Queue the latest availability state for publication.
     *
     * @param index Configured publishing service index.
     * @param is_retry True for an automatic retry of a failed
     *                 publication. False for a new request.
     */
    void RequestAvailabilityPublication(
        ServiceIndex index,
        bool is_retry = false) noexcept;  

    // --------------------------------------------------
    // Immutable configuration
    // --------------------------------------------------

    const TransportRole role_;

    const TransportConfig config_;

    // --------------------------------------------------
    // Concrete SOCom resources
    // --------------------------------------------------

    std::unique_ptr<Impl> impl_;

    // --------------------------------------------------
    // Callback handlers
    // --------------------------------------------------

    /**
     * @brief Incoming availability callback.
     */
    AvailabilityHandler availability_handler_;

    /**
     * @brief Incoming DDS CDR callback.
     */
    DataHandler data_handler_;

    /**
     * @brief Peer lifecycle callbacks.
     */
    LinkHandler link_down_handler_;

    LinkHandler link_up_handler_;

    // --------------------------------------------------
    // Synchronization
    // --------------------------------------------------

    /**
     * @brief Protect preparation, activation and
     * transport lifecycle transitions.
     *
     * Never hold this mutex while waiting for
     * callbacks that may need it.
     */
    mutable std::mutex lifecycle_mutex_;

    /**
     * @brief Protect callback registration and
     * callback admission state.
     *
     * Do not hold it while invoking application
     * handlers.
     */
    mutable std::mutex callback_mutex_;

    /**
     * Do not invoke callbacks while holding it.
     */
    // TODO: one lock for all services: while SendAvailability(false) waits in the
    // blocking disable(), sends of unrelated services wait too. Consider one lock
    // per service and calling disable() outside the senders' lock.
    mutable std::mutex sd_mutex_;

    /**
     * @brief Wake shutdown when all admitted
     * incoming callbacks have completed.
     */
    std::condition_variable callback_drained_;

    /**
     * @brief Number of currently admitted
     * incoming callbacks.
     *
     * Protected by callback_mutex_.
     */
    std::size_t in_flight_callbacks_{0};

    /**
     * @brief Whether new incoming callbacks
     * may be admitted.
     *
     * Protected by callback_mutex_.
     */
    bool accepting_callbacks_{false};

    /**
     * @brief Protect outgoing publication admission
     * and draining.
     */
    mutable std::mutex send_mutex_;

    std::condition_variable send_drained_;

    std::size_t in_flight_sends_{0};

    bool accepting_sends_{false};

    /** Protected by send_mutex_.
     *
     * Counts writable samples still owned by application
     * code, including samples between Allocate() and
     * SendSample().
     */
    std::size_t outstanding_samples_{0U};

    // --------------------------------------------------
    // Native IPC connection monitoring
    // --------------------------------------------------
    
    // TODO: Replace periodic IPC connection polling with native
    // connection lifecycle notifications from the SOCom Gateway
    // IPC Binding once the required API is available.
    //
    // The current polling mechanism:
    // - Introduces periodic CPU wake-ups even when the connection
    //   state remains unchanged.
    // - Introduces connection notification latency depending on
    //   the polling interval and thread scheduling.
    // - May miss a complete disconnect/reconnect transition
    //   occurring between two consecutive observations.
    //
    // The future solution shall preserve ordered link-up/link-down
    // transitions, support rapid DDSD restarts, and dispatch
    // application link handlers outside the native SOCom callback
    // context to avoid potential circular waits
    static constexpr std::chrono::milliseconds
        kConnectionMonitorInterval{10};

    std::thread connection_monitor_thread_;

    std::atomic<bool> connection_monitor_stop_{true};

    std::mutex connection_monitor_mutex_;

    std::condition_variable connection_monitor_cv_;

    // Bounded FIFO: one pending index per publishing service. The latest
    // availability and generation remain in ServiceResource. The worker owns
    // one additional popped index on its stack, allowing the same service to
    // be queued again during processing. No runtime queue allocation.
    // All queue fields are protected by connection_monitor_mutex_. Never hold
    // that mutex while taking a service mutex or calling native SOCom.
    std::vector<ServiceIndex> pending_services_;
    std::size_t pending_head_{0U};
    std::size_t pending_tail_{0U};
    std::size_t pending_count_{0U};
    /**
     * @brief Delay between failed availability publication attempts.
     */
    static constexpr std::chrono::milliseconds
        kAvailabilityRetryDelay{10};

    /**
     * @brief Maximum automatic retries after the initial
     *        failed availability publication attempt.
     */
    static constexpr std::uint32_t
        kMaxAvailabilityRetries{10U};

    // --------------------------------------------------
    // Connection state
    // --------------------------------------------------

    std::atomic<bool> connected_{false};

    // TODO: subscription happens per service now. A flag per service, set in the
    // server's on_event_subscription_change, would give a clear "not subscribed
    // yet" error for the first sends after SendAvailability(true).
    std::atomic<bool> subscribed_{false};

    std::atomic<bool> peer_subscribed_{false};

    // --------------------------------------------------
    // Lifecycle state
    // --------------------------------------------------

    std::atomic<bool> prepared_{false};

    std::atomic<bool> started_{false};

    std::atomic<bool> stopping_{false};

    std::atomic<bool> ingress_stopped_{false};

    std::atomic<bool> resources_released_{false};

};

} // namespace dds_gateway::network

#endif  // DDS_GATEWAY_NETWORK_SOCOM_TRANSPORT_H