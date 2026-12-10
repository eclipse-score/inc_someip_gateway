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

#include "score/dds_gateway/include/gatewayd/LocalServiceManager.h"
#include "score/dds_gateway/include/error/DdsGwError.h"
#include "score/mw/log/logging.h"
#include "score/mw/com/types.h"
#include "score/os/unistd.h"

#include <score/assert.hpp>

#include <memory>
#include <string_view>

#ifndef SCORE_ASSERT
#define SCORE_ASSERT(condition) SCORE_LANGUAGE_FUTURECPP_ASSERT(condition)
#endif

namespace dds_gateway::service {

namespace {

// True while this thread is inside GenericProxy::StartFindService(). mw::com calls the discovery
// callback there, on the calling thread, for a service that is already offered ("sync"); for a
// service offered later, LoLa's discovery thread calls it ("async").
thread_local bool t_inside_start_find_service{false};

/// The calling thread's id from S-CORE's OS layer (the TID that ps -L and gdb show).
std::int64_t CurrentThreadId() noexcept
{
    // Default() instead of the process-wide instance(), as score/os/unistd.h asks library code to do.
    static const std::unique_ptr<score::os::Unistd> unistd = score::os::Unistd::Default();
    return unistd->gettid();
}

}  // namespace

/**
 * @brief Constructs a LocalServiceManager instance.
 *
 * Stores immutable references to the parsed configuration, compiled type registry,
 * dynamic serializer, and outbound SOCom transport channel.
 *
 * @param config Parsed gateway configuration containing local service groups.
 * @param types Registry of compiled dynamic types for sample validation.
 * @param serializer Stateless CDR serializer for payload transformation.
 * @param transport Active transport channel communicating with DDSD.
 */
LocalServiceManager::LocalServiceManager(
    const config::ParsedConfig& config,
    const dds::TypeRegistry& types,
    const dds::DynamicSerializer& serializer,
    network::SocomTransport& transport)
    : config_(config),
      types_(types),
      serializer_(serializer),
      transport_(transport) {}

/**
 * @brief Destructor for LocalServiceManager.
 *
 * Guarantees that continuous discovery is stopped and all retained proxy instances
 * are safely drained and detached before manager destruction.
 */
LocalServiceManager::~LocalServiceManager() noexcept {
    Shutdown();
}

/**
 * @brief Initializes the local service registry and pre-allocates the availability snapshot.
 *
 * Executes once during gateway startup:
 * 1. Checks if already initialized (idempotent).
 * 2. Pre-allocates LocalServiceInstance for each configured service.
 * 3. Resolves stable SOCom service indices and pre-allocates the availability snapshot array.
 * 4. Populates registry entries with configuration pointers and proxy instances.
 *
 * @return score::Result<void> Ok on success.
 */
score::Result<void> LocalServiceManager::Initialize() {
    std::lock_guard<std::mutex> pub_lock(publication_mutex_);

    if (initialized_) {
        return {};
    }

    registry_.clear();
    snapshot_.clear();
    snapshot_.reserve(config_.local_services.size());

    for (const auto& group : config_.local_services) {
        ProviderId provider_id = group.expected_provider_id.value_or(config_.local_provider_id);
        network::SdKey sd_key{provider_id, group.key.service_id, group.key.instance_id};

        // Resolve stable SOCom service resource index (the instance sends with it).
        // A service the transport does not know can be neither offered nor sent: skip it.
        // (Never substitute another number: it may be another service's entry in the
        // transport's table, and that service would be offered to ddsd instead.)
        auto resolve_result = transport_.ResolveService(
            provider_id,
            group.key.service_id,
            group.key.instance_id,
            network::TransportDirection::kMwcomToDds);
        if (!resolve_result.has_value()) {
            score::mw::log::LogError()
                << "[gatewayd] SocomTransport::ResolveService failed for service: "
                << group.key.service_id << "/" << group.key.instance_id
                << " (provider " << provider_id << "): " << resolve_result.error().Message();
            continue;
        }
        const network::ServiceIndex service_index = resolve_result.value();

        // Pre-allocate LocalServiceInstance during boot time (zero runtime allocation)
        auto instance_result = LocalServiceInstance::Initialize(
            group,
            types_,
            serializer_,
            transport_,
            service_index);

        if (!instance_result.has_value()) {
            // Independent service failure must not stop other services.
            score::mw::log::LogError()
                << "[gatewayd] LocalServiceInstance::Initialize failed for service: "
                << group.key.service_id << "/" << group.key.instance_id
                << ": " << instance_result.error().Message();
            continue;
        }

        // Assign fixed slot in snapshot array only after successful instance creation
        std::size_t snapshot_index = snapshot_.size();
        snapshot_.push_back(AvailabilityState{service_index, /*available=*/false, /*pending=*/true, /*ready=*/true, /*attempts=*/0U});

        Entry entry{};
        entry.config = &group;
        entry.service = group.key;
        entry.sd_key = sd_key;
        entry.service_index = service_index;
        entry.snapshot_index = snapshot_index;
        entry.proxy = std::move(instance_result).value();

        registry_[group.key] = std::move(entry);
    }

    // Release barrier guarantees all registry and snapshot memory is fully committed
    // and visible to all CPU cores before initialized_ transitions to true.
    initialized_.store(true, std::memory_order_release);
    return {};
}

/**
 * @brief Starts continuous service discovery for all configured local services.
 *
 * Iterates through the registered services and registers continuous discovery via
 * mw::com GenericProxy::StartFindService().
 *
 * In case an individual service fails to start discovery, an error is logged and
 * discovery proceeds for remaining healthy services (graceful degradation).
 *
 * @return score::Result<void> Ok on success, or NotInitialized if called before Initialize().
 */
score::Result<void> LocalServiceManager::StartDiscovery() {
    // Acquire barrier synchronizes with Initialize() release store, ensuring registry_
    // is fully visible before reading without a mutex lock.
    if (!initialized_.load(std::memory_order_acquire)) {
        score::mw::log::LogError() << "[gatewayd] LocalServiceManager::StartDiscovery called before Initialize";
        return score::MakeUnexpected(::dds::DdsGwError::NotInitialized);
    }

    if (stopping_.load(std::memory_order_acquire)) {
        return score::MakeUnexpected(::dds::DdsGwError::PreconditionNotMet);
    }

    for (auto& [service_key, entry] : registry_) {
        if (!entry.config || !entry.proxy || entry.discovery_handle.has_value()) {
            continue;
        }

        // 1. Create mwcom instance specifier from configured shortname path
        auto specifier_result = score::mw::com::InstanceSpecifier::Create(std::string{entry.config->instance_specifier});
        if (!specifier_result.has_value()) {
            // Independent service failure must not stop other services.
            score::mw::log::LogError() << "[gatewayd] Invalid instance specifier '"
                                       << entry.config->instance_specifier << "' for service "
                                       << entry.service.service_id << "/" << entry.service.instance_id << ": "
                                       << specifier_result.error().Message()
                                       << ". Continuing discovery for remaining services.";
            continue;
        }

        // 2. Register continuous discovery callback with mw::com
        // MWCOM may invoke the discovery callback synchronously on the calling thread
        // if the service is already running on the ECU.
        // The callback must not depend on discovery_handle being assigned before StartFindService returns.
        // The registry structure is immutable after Initialize() and safe for concurrent reads.
        score::mw::log::LogDebug() << "[gatewayd] StartFindService: service_id=" << service_key.service_id
                                   << ", instance_id=" << service_key.instance_id
                                   << ", tid=" << CurrentThreadId() << " ("
                                   << entry.config->instance_specifier << ")";
        t_inside_start_find_service = true;
        auto find_result = GenericProxy::StartFindService(
            [this, service_key](DiscoveredHandles handles, DiscoveryHandle) {
                OnDiscoveryChanged(service_key, handles);
            },
            specifier_result.value());
        t_inside_start_find_service = false;

        if (!find_result.has_value()) {
            // Independent service failure must not stop other services.
            score::mw::log::LogError() << "[gatewayd] StartFindService failed for '"
                                       << entry.config->instance_specifier << "': "
                                       << find_result.error().Message()
                                       << ". Continuing discovery for remaining services.";
            continue;
        }

        entry.discovery_handle = find_result.value();
    }

    score::mw::log::LogInfo() << "[gatewayd] Local service discovery initiated for "
                              << registry_.size() << " configured services";

    return {};
}

/**
 * @brief Handles DDSD connection establishment.
 *
 * EPOCH USAGE & RATIONALE:
 * ConnectionEpoch is a monotonically increasing counter representing the distinct lifecycle
 * generation of a connection session between gatewayd and ddsd.
 *
 * Upon connection, connection_epoch_ is updated to the newly established epoch, immediately
 * invalidating any older epochs. Enables sample forwarding across all currently available local
 * proxy instances and replays the authoritative availability snapshot so the peer receives
 * the cluster state.
 *
 * @param epoch The active connection epoch assigned by transport.
 * @return score::Result<void> Ok on successful snapshot publication.
 */
score::Result<void> LocalServiceManager::OnDdsdConnected(ConnectionEpoch epoch) {
    std::lock_guard<std::mutex> lock(publication_mutex_);

    if (stopping_.load(std::memory_order_acquire)) {
        return {};
    }

    score::mw::log::LogInfo() << "[gatewayd] DDSD connected, established connection epoch: " << epoch;

    connection_epoch_ = epoch;
    connected_ = true;

    // Retry only failed SOCom registrations.
    // Successfully registered states are already maintained by SOCom.
    (void)PublishSnapshot(epoch);

    // Enable forwarding only for eligible services.
    for (auto& [service_key, entry] : registry_) {
        ReconcileForwardingLocked(entry);
    }

    return {};
}

/**
 * @brief Handles DDSD disconnection or crash notifications from the transport layer.
 *
 * EPOCH USAGE & RATIONALE:
 * In asynchronous multi-threaded environments, transport disconnection signals from a prior
 * connection session may arrive delayed or out-of-order after a newer reconnection session
 * has already been established.
 *
 * To prevent race conditions where a delayed disconnect from an older session inappropriately
 * tears down an active, healthy reconnection:
 * - We check whether the incoming disconnect epoch strictly matches connection_epoch_.
 * - Stale disconnects (epoch != connection_epoch_) are logged and discarded as no-ops.
 * - Matching disconnects transition connected_ to false and disable forwarding across all
 *   local proxies, preventing buffer bloat and queue stalls while ddsd is down.
 *
 * @param epoch The connection epoch generation being reported as disconnected.
 */
void LocalServiceManager::OnDdsdDisconnected(ConnectionEpoch epoch) noexcept {
    std::lock_guard<std::mutex> lock(publication_mutex_);

    // Stale/delayed disconnect notifications from older connection cycles must be ignored
    // to prevent severing an already active, re-established connection session.
    if (epoch != connection_epoch_) {
        score::mw::log::LogWarn() << "[gatewayd] Ignoring stale DDSD disconnect for epoch "
                                  << epoch << " (active epoch is " << connection_epoch_ << ")";
        return;
    }

    connected_ = false;

    score::mw::log::LogWarn() << "[gatewayd] DDSD disconnected for epoch " << epoch
                              << "; paused sample forwarding across all local proxies";

    for (auto& [service_key, entry] : registry_) {
        ReconcileForwardingLocked(entry);
    }
}

/**
 * @brief Stops continuous discovery without destroying proxies.
 *
 * Unregisters all active discovery handles via GenericProxy::StopFindService().
 */
void LocalServiceManager::StopDiscoveryAndDrain() noexcept {
    for (auto& [service_key, entry] : registry_) {
        if (entry.discovery_handle.has_value()) {
            GenericProxy::StopFindService(entry.discovery_handle.value());
            entry.discovery_handle.reset();
        }
    }
}

/**
 * @brief Shuts down the LocalServiceManager completely.
 *
 * 1. Halts discovery listeners.
 * 2. Unsubscribes and drains all active local proxy instances.
 * 3. Clears the registry.
 */
void LocalServiceManager::Shutdown() noexcept {
    // Atomic check-and-set latch ensures strictly single-entry teardown execution,
    // eliminating check-then-act race conditions across concurrent callers.
    if (!initialized_.load(std::memory_order_acquire) ||
        stopping_.exchange(true, std::memory_order_acq_rel)) {
        return;
    }

    // Close admission and wait for all currently admitted MWCOM discovery callbacks.
    lifecycle_gate_.StopAndDrain();

    // MWCOM StopFindService marks searches obsolete.
    // No registry_mutex_ or publication_mutex_ is held.
    StopDiscoveryAndDrain();

    for (auto& [service_key, entry] : registry_) {
        if (entry.proxy) {
            entry.proxy->DisableForwarding();
        }
    }

    for (auto& [service_key, entry] : registry_) {
        if (entry.proxy) {
            // Includes outgoing and receive callback draining.
            // Potentially blocking; no manager mutex held.
            entry.proxy->UnsubscribeAndDrain();
        }
    }


    //Explicitly withdraw all active services before clearing state
    for (const auto& state : snapshot_)
    {
        if (state.service_index != network::kInvalidServiceIndex && state.available)
        {
            const auto result = transport_.SendAvailability(state.service_index, false);
            if (!result.has_value())
            {
                score::mw::log::LogError()
                    << "[gatewayd] Shutdown withdrawal failed"
                    << ", service_index=" << state.service_index
                    << ": " << result.error().Message();
            }
        }
    }
    // Destroy retained proxy objects only after draining.
    registry_.clear();
    snapshot_.clear();

    SCORE_ASSERT(registry_.empty());
    SCORE_ASSERT(snapshot_.empty());

    connected_ = false;
    initialized_ = false;
}

/**
 * @brief Callback invoked by  mw::com when service instances are offered or stopped.
 *
 * Enforces Sequence Diagram 03 (StopOffer / OfferService lifecycle):
 * - StopOffer (handles is empty):
 *   1. Pauses forwarding on existing proxy via DisableForwarding() (retains proxy).
 *   2. Updates snapshot to unavailable.
 *   3. If DDSD is connected, publishes availability update to DDSD.
 * - OfferService (handles non-empty):
 *   1. If first discovery, binds discovered GenericProxy via BindDiscoveredProxy().
 *   2. Updates snapshot to available.
 *   3. If DDSD is connected, publishes availability update to DDSD and enables forwarding.
 *
 * @param service The ServiceKey identifying the service.
 * @param handles List of discovered service handles matching the instance specifier.
 */
void LocalServiceManager::OnDiscoveryChanged(
    ServiceKey service,
    const DiscoveredHandles& handles) {

    LifecycleGate::Admission admission(lifecycle_gate_);
    if (!admission) {
        return; // Shutdown is ongoing; safely drop discovery notification
    }

    score::mw::log::LogDebug() << "[gatewayd] Discovery callback: service_id=" << service.service_id
                               << ", instance_id=" << service.instance_id << ", handles=" << handles.size()
                               << ", tid=" << CurrentThreadId() << ", mode="
                               << (t_inside_start_find_service ? std::string_view{"sync"}
                                                               : std::string_view{"async"});

    // Note: Registry access requires no lock here:
    // 1. The registry container is structurally immutable after Initialize() (no insertions/erasures).
    // 2. MWCOM's ServiceDiscoveryClient serializes all discovery callbacks under its internal worker_mutex_.
    // 3. Mutable publication/snapshot state is protected independently via publication_mutex_.

    auto it = registry_.find(service);
    if (it == registry_.end() || !it->second.proxy) {
        score::mw::log::LogWarn() << "[gatewayd] Received discovery notification for unregistered or uninitialized service: "
                                  << service.service_id;
        return;
    }

    Entry& entry = it->second;

    if (handles.empty()) {
        HandleStopOffer(entry);
        return;
    }

    // Deployment contract: only one provider is expected per ServiceKey.
    //
    // If MWCOM reports multiple matching handles, preserve the
    // current first-handle fallback and emit a diagnostic.
    //
    // TODO(DISCOVERY):
    // Validate provider identity and handle stability across
    // discovery updates. Never silently rebind an existing
    // GenericProxy to a different provider.
    if (handles.size() > 1U) {
        score::mw::log::LogWarn()
            << "[gatewayd] Multiple handles discovered (" << handles.size()
            << ") for service: " << entry.service.service_id << "/" << entry.service.instance_id
            << "; binding to primary handle";
    }

    // Discard duplicate handles: bind only to the primary handle (handles.front())
    // Executes strictly on first discovery; subsequent re-offers reuse the bound proxy
    if (!entry.proxy->HasBoundProxy()) {
        const auto& primary_handle = handles.front();
        auto bind_res = BindDiscoveredProxy(entry, primary_handle);
        if (!bind_res.has_value()) {
            score::mw::log::LogError() << "[gatewayd] Failed to bind discovered proxy for service: "
                                       << entry.service.service_id << "/" << entry.service.instance_id;
            return;
        }
    } else {
        // On subsequent re-offers: retry subscription for any events where subscribed == false
        auto sub_res = entry.proxy->Subscribe();
        if (!sub_res.has_value()) {
            score::mw::log::LogError()
                << "[gatewayd] Failed to re-subscribe events for service: "
                << entry.service.service_id << "/" << entry.service.instance_id
                << ": " << sub_res.error().Message();
            return;
        }
    }

    HandleOffer(entry);
}

void LocalServiceManager::HandleStopOffer(Entry& entry) {
    if (!entry.proxy) {
        return;
    }

    score::mw::log::LogInfo() << "[gatewayd] Local service stopped offering: service_id="
                              << entry.service.service_id << ", instance_id=" << entry.service.instance_id;

    {
        std::lock_guard<std::mutex> lock(publication_mutex_);

        // Prevent new samples entering the forwarding path.
        entry.proxy->DisableForwarding();

        UpdateSnapshotEntry(entry, false);

        // Prevent a concurrent connection callback from
        // applying StopOffer before admitted data drains.
        snapshot_[entry.snapshot_index].ready_to_publish = false;
    }

    // No manager mutex held while waiting.
    entry.proxy->DrainForwarding();

    {
        std::lock_guard<std::mutex> lock(publication_mutex_);

        snapshot_[entry.snapshot_index].ready_to_publish = true;

        // Register StopOffer even when DDSD is disconnected.
        (void)PublishSnapshotEntry(
            entry.snapshot_index,
            connection_epoch_);

        ReconcileForwardingLocked(entry);
    }
}

void LocalServiceManager::HandleOffer(Entry& entry) {
    if (!entry.proxy) {
        return;
    }

    // Info: a local service appearing is a rare, meaningful state change (like the
    // transport's offer and withdraw logs), and integration tests check for it.
    score::mw::log::LogInfo() << "[gatewayd] Local service offered: service_id="
                              << entry.service.service_id << ", instance_id=" << entry.service.instance_id;

    std::lock_guard<std::mutex> lock(publication_mutex_);

    UpdateSnapshotEntry(entry, true);

    auto& state = snapshot_[entry.snapshot_index];
    state.ready_to_publish = true;
    
    (void)PublishSnapshotEntry(
        entry.snapshot_index,
        connection_epoch_);

    ReconcileForwardingLocked(entry);
}

void LocalServiceManager::ReconcileForwardingLocked(
    Entry& entry) noexcept
{
    if (!entry.proxy) {
        return;
    }

    const auto& state = snapshot_[entry.snapshot_index];

    const bool should_forward =
        connected_ &&
        state.available &&
        state.ready_to_publish &&
        !state.publication_pending;

    if (should_forward) {
        entry.proxy->EnableForwarding();
    } else {
        entry.proxy->DisableForwarding();
    }
}

/**
 * @brief Binds a discovered GenericProxy to an initialized LocalServiceInstance.
 *
 * Transfers ownership of GenericProxy to entry.proxy and subscribes to events.
 * Zero dynamic heap allocations are performed.
 *
 * @param entry Target registry entry containing pre-allocated proxy instance.
 * @param handle Discovered mwcom service handle.
 * @return score::Result<void> Ok on success, or specific error code on failure.
 */
score::Result<void> LocalServiceManager::BindDiscoveredProxy(
    Entry& entry,
    const ServiceHandle& handle) {

    if (!entry.config || !entry.proxy) {
        return score::MakeUnexpected(::dds::DdsGwError::PreconditionNotMet);
    }

    // 1. Create GenericProxy from discovered handle
    auto proxy_result = GenericProxy::Create(handle);
    if (!proxy_result.has_value()) {
        score::mw::log::LogError()
            << "[gatewayd] GenericProxy::Create failed for service: "
            << entry.config->key.service_id << "/" << entry.config->key.instance_id;
        return score::MakeUnexpected(::dds::DdsGwError::ProxyCreationFailed);
    }

    // 2. Bind GenericProxy to pre-allocated LocalServiceInstance (zero heap allocation)
    auto bind_result = entry.proxy->BindProxy(
        std::move(proxy_result.value()),
        *entry.config);

    if (!bind_result.has_value()) {
        score::mw::log::LogError()
            << "[gatewayd] LocalServiceInstance::BindProxy failed for service: "
            << entry.config->key.service_id << "/" << entry.config->key.instance_id
            << ": " << bind_result.error().Message();
        return bind_result;
    }

    // 3. Subscribe to all configured events on this proxy
    auto sub_result = entry.proxy->Subscribe();
    if (!sub_result.has_value()) {
        score::mw::log::LogWarn()
            << "[gatewayd] LocalServiceInstance::Subscribe failed for service: "
            << entry.config->key.service_id << "/" << entry.config->key.instance_id
            << ": " << sub_result.error().Message();
        return sub_result;
    }

    return {};
}

/**
 * @brief Update local authoritative availability.
 *
 * Deduplicates availability updates: returns true only if the state transitioned.
 *
 * @param entry Target registry entry.
 * @param available The new availability state.
 * @return true if the state changed, false if duplicate/unchanged.
 */
bool LocalServiceManager::UpdateSnapshotEntry(
    const Entry& entry,
    bool available)
{
    auto& state = snapshot_[entry.snapshot_index];

    if (state.available == available) {
        return false;
    }

    state.available = available;
    state.publication_pending = true;
    state.attempts = 0U;

    return true;
}

/**
 * @brief Replay every service state to the current DDSD.
 *
 * Replays every configured service state across SOCom shared memory.
 *
 * @param epoch Active connection epoch.
 * @return score::Result<void> Ok on success.
 */
score::Result<void>
LocalServiceManager::PublishSnapshot(
    ConnectionEpoch epoch)
{
    for (std::size_t i = 0U; i < snapshot_.size(); ++i) {
        if (!snapshot_[i].publication_pending ||
            !snapshot_[i].ready_to_publish) {
            continue;
        }

        // One failure must not prevent other services
        // from being synchronized.
        (void)PublishSnapshotEntry(i, epoch);
    }

    // Partial failures remain visible through
    // publication_pending and diagnostic counters.
    return {};
}

/**
 * @brief Apply one pending availability state to SOCom.
 *
 * @param index Index in snapshot array.
 * @param epoch Active connection epoch.
 * @return score::Result<void> Ok on success, BadParameter if index out of bounds.
 */
score::Result<void>
LocalServiceManager::PublishSnapshotEntry(
    std::size_t index,
    ConnectionEpoch epoch)
{
    // Epoch is retained for compatibility with the
    // existing API. Availability registration itself
    // is independent of DDSD connection epochs.
    (void)epoch;

    SCORE_ASSERT(index < snapshot_.size());

    auto& state = snapshot_[index];

    if (!state.publication_pending ||
        !state.ready_to_publish) {
        return {};
    }

    if (state.attempts >= kMaxPublicationAttempts) {
        // Keep pending state for diagnostics.
        // No SOCom call is made after exhaustion.
        return {};
    }

    ++state.attempts;

    // TODO(CONCURRENCY):
    // The caller currently holds publication_mutex_ while
    // executing SendAvailability().
    //
    // SOCom connector enable/disable operations may block or
    // require progress from the native SOCom IPC context.
    //
    // A synchronous link callback entering OnDdsdConnected()
    // or OnDdsdDisconnected() may attempt to acquire
    // publication_mutex_, resulting in a circular wait.
    //
    // Resolve together with the SOCom control-callback
    // dispatch design. Do not simply release publication_mutex_
    // here, as that would allow concurrent availability
    // transitions to be applied out of order.

    const auto result = transport_.SendAvailability(
        state.service_index,
        state.available);

    if (result.has_value()) {
        state.publication_pending = false;
        state.attempts = 0U;
        return {};
    }

    score::mw::log::LogWarn()
        << "[gatewayd] SOCom availability registration failed"
        << ", snapshot index: " << index
        << ", attempt: "
        << static_cast<unsigned>(state.attempts);

    // state.available remains unchanged.
    // state.publication_pending remains true.
    return result;
}

} // namespace dds_gateway::service
