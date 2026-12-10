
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

#ifndef DDS_GATEWAY_GATEWAYD_LOCAL_SERVICE_MANAGER_H
#define DDS_GATEWAY_GATEWAYD_LOCAL_SERVICE_MANAGER_H

#include "score/dds_gateway/include/configparser/Config.h"
#include "score/dds_gateway/include/types/GatewayTypes.h"

#include "score/dds_gateway/include/gatewayd/LocalServiceInstance.h"

#include "score/dds_gateway/include/types/TypeRegistry.h"
#include "score/dds_gateway/include/gatewayd/serialization/DynamicSerializer.h"
#include "score/dds_gateway/include/network/SocomTransport.h"

#include "score/mw/com/impl/find_service_handle.h"
#include "score/mw/com/impl/find_service_handler.h"
#include "score/mw/com/impl/generic_proxy.h"
#include "score/mw/com/impl/handle_type.h"

#include "score/result/result.h"

#include <atomic>
#include <cstddef>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <vector>

namespace dds_gateway::service {

/**
 * @brief Manage local mw::com services and
 * publish their availability to DDSD.
 *
 * All registry and snapshot entries are prepared
 * before discovery starts.
 *
 * The first valid discovery binds the GenericProxy
 * synchronously inside the discovery callback.
 *
 * Normal StopOffer/Offer transitions reuse
 * the retained LocalServiceInstance.
 *
 * DDSD reconnection replays the complete snapshot.
 */
class LocalServiceManager final {
public:
    using GenericProxy =
        LocalServiceInstance::GenericProxy;

    using ServiceHandle =
        GenericProxy::HandleType;

    using DiscoveryHandle =
        score::mw::com::impl::FindServiceHandle;

    using DiscoveredHandles =
        score::mw::com::impl::
            ServiceHandleContainer<ServiceHandle>;

    LocalServiceManager(
        const config::ParsedConfig& config,
        const dds::TypeRegistry& types,
        const dds::DynamicSerializer& serializer,
        network::SocomTransport& transport);

    ~LocalServiceManager() noexcept;

    LocalServiceManager(
        const LocalServiceManager&) = delete;

    LocalServiceManager& operator=(
        const LocalServiceManager&) = delete;

    /**
     * @brief Build the complete local registry.
     *
     * - Validate configured service groups.
     * - Create one Entry per configured service.
     * - Prepare outgoing SdKey values.
     * - Allocate the fixed-size availability snapshot.
     * - Initialize all availability values to false.
     * - Assign stable snapshot indices.
     *
     * Does not create GenericProxy instances.
     * Does not register discovery callbacks.
     */
    score::Result<void> Initialize();

    /**
     * @brief Register continuous discovery.
     *
     * For each configured service:
     *
     * - Construct InstanceSpecifier.
     * - Call GenericProxy::StartFindService().
     * - Capture this manager and the stable ServiceKey.
     * - Store the returned FindServiceHandle.
     *
     * The callback must not depend on the returned
     * discovery handle already being stored.
     *
     * Individual registration failures log an error and
     * proceed for remaining services (graceful degradation).
     */
    score::Result<void> StartDiscovery();

    /**
     * @brief Synchronize availability state with DDSD.
     *
     * Synchronize pending or available service states with SOCom.
     *
     * Enables sample forwarding for all eligible local proxies.
     */
    score::Result<void> OnDdsdConnected(
        ConnectionEpoch epoch);

    /**
     * @brief Invalidate the disconnected DDSD epoch.
     *
     * Retain local proxies, subscriptions,
     * discovery registrations and snapshot state.
     */
    void OnDdsdDisconnected(
        ConnectionEpoch epoch) noexcept;

    /**
     * @brief Stop discovery and drain callbacks.
     *
     * StopFindService() is called using each
     * retained SDK FindServiceHandle.
     *
     * Do not release registry entries until
     * callbacks have completed.
     */
    void StopDiscoveryAndDrain() noexcept;

    /**
     * @brief Final local-service shutdown.
     *
     * - Stop discovery.
     * - Permanently close forwarding.
     * - Drain outgoing operations.
     * - Remove receive handlers.
     * - Drain receive callbacks.
     * - Destroy retained proxies.
     */
    void Shutdown() noexcept;

private:
    friend class LocalServiceManagerTest;
    friend class LocalServiceIntegrationTest;

    static constexpr std::uint8_t kMaxPublicationAttempts{3U};

    /**
     * @brief Authoritative availability record.
     *
     * Only the available field changes during
     * normal discovery.
     */
    struct AvailabilityState final {
        network::ServiceIndex service_index{network::kInvalidServiceIndex};

        // Latest local MWCOM service availability.
        bool available{false};

        // True if SOCom must apply the latest state.
        bool publication_pending{true};

        // False while StopOffer waits for admitted sends.
        bool ready_to_publish{true};

        // Number of attempts for the current state/epoch.
        std::uint8_t attempts{0U};
    };

    /**
     * @brief One configured local service.
     *
     * Registry entries are never erased while
     * discovery callbacks remain registered.
     */
    struct Entry final {
        const config::ServiceGroup* config{nullptr};

        ServiceKey service{};

        network::SdKey sd_key{};

        network::ServiceIndex service_index{network::kInvalidServiceIndex};

        std::size_t snapshot_index{0U};

        // SDK discovery registration.
        std::optional<DiscoveryHandle>
            discovery_handle;

        // Owns the persistent GenericProxy.
        std::unique_ptr<LocalServiceInstance> proxy;
    };

    /**
     * @brief Process one discovery notification.
     *
     * Empty handles:
     *   Disable forwarding, retain the proxy
     *   and publish unavailable if changed.
     *
     * Nonempty handles:
     *   Bind the GenericProxy if not already bound,
     *   otherwise reuse it.
     *
     *   Enable forwarding only after successful
     *   initialization.
     *
     *   Publish available if changed.
     */
    void OnDiscoveryChanged(
        ServiceKey service,
        const DiscoveredHandles& handles);

    /**
     * @brief Bind discovered GenericProxy to pre-allocated instance.
     *
     * GenericProxy::Create()
     * LocalServiceInstance::BindProxy()
     * LocalServiceInstance::Subscribe()
     */
    score::Result<void> BindDiscoveredProxy(
        Entry& entry,
        const ServiceHandle& handle);

    /**
     * @brief Update local authoritative availability.
     *
     * Caller holds publication_mutex_.
     *
     * Returns true if availability changed.
     */
    bool UpdateSnapshotEntry(
        const Entry& entry,
        bool available);

    /**
     * @brief  Replay every service state to the current DDSD . 
     *
     * Caller holds publication_mutex_.
     */
    score::Result<void> PublishSnapshot(
        ConnectionEpoch epoch);

    /**
     * @brief Apply one pending availability state to SOCom.
     *
     * Caller holds publication_mutex_.
     */
    score::Result<void> PublishSnapshotEntry(
        std::size_t index,
        ConnectionEpoch epoch);

    /**
     * @brief Reconcile sample forwarding with DDSD readiness
     * and the latest availability publication state.
     *
     * @pre publication_mutex_ is held.
     */
    void ReconcileForwardingLocked(Entry& entry) noexcept;

    void HandleOffer(Entry& entry);

    void HandleStopOffer(Entry& entry);

    const config::ParsedConfig& config_;

    const dds::TypeRegistry& types_;

    const dds::DynamicSerializer& serializer_;

    network::SocomTransport& transport_;

    // TODO(PERF): Benchmark lookup latency with std::map. If profiling reveals
    // lookup overhead on high-frequency paths, replace with a contiguous sorted
    // vector indexed by pre-resolved ServiceIndex for O(1) bounded execution.
    std::map<ServiceKey, Entry> registry_;

    std::vector<AvailabilityState> snapshot_;

    // Serializes snapshot changes and publication.
    mutable std::mutex publication_mutex_;

    ConnectionEpoch connection_epoch_{0};

    // Hardware-atomic lifecycle flags ensuring race-free concurrency across threads.
    // Acquire/Release memory ordering guarantees visibility of immutable registry state.
    std::atomic<bool> connected_{false};
    std::atomic<bool> stopping_{false};
    std::atomic<bool> initialized_{false};

    /**
     * @brief Concurrency gatekeeper for service discovery callbacks.
     *
     * Prevents race conditions during daemon shutdown by ensuring active
     * discovery callbacks drain before destruction, and rejecting new callbacks.
     */
    class LifecycleGate final {
    public:
        class Admission final {
        public:
            explicit Admission(LifecycleGate& gate) noexcept
                : gate_(&gate) {
                std::lock_guard<std::mutex> lock(gate_->mutex_);
                if (!gate_->stopping_) {
                    ++gate_->active_;
                    admitted_ = true;
                }
            }

            ~Admission() noexcept {
                if (!admitted_) {
                    return;
                }
                std::lock_guard<std::mutex> lock(gate_->mutex_);
                --gate_->active_;
                if (gate_->active_ == 0U) {
                    gate_->drained_.notify_all();
                }
            }

            Admission(const Admission&) = delete;
            Admission& operator=(const Admission&) = delete;
            Admission(Admission&&) = delete;
            Admission& operator=(Admission&&) = delete;

            explicit operator bool() const noexcept {
                return admitted_;
            }

        private:
            LifecycleGate* gate_{nullptr};
            bool admitted_{false};
        };

        void StopAndDrain() noexcept {
            std::unique_lock<std::mutex> lock(mutex_);
            stopping_ = true;
            drained_.wait(lock, [this]() noexcept {
                return active_ == 0U;
            });
        }

    private:
        friend class Admission;

        std::mutex mutex_;
        std::condition_variable drained_;
        bool stopping_{false};
        std::size_t active_{0U};
    };

    LifecycleGate lifecycle_gate_;
};

} // namespace dds_gateway::service

#endif // DDS_GATEWAY_GATEWAYD_LOCAL_SERVICE_MANAGER_H
