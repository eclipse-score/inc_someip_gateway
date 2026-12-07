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

#include "score/dds_gateway/include/gatewayd/LocalServiceInstance.h"
#include "score/dds_gateway/include/error/DdsGwError.h"
#include "score/dds_gateway/include/types/DynamicType.h"
#include "score/mw/log/logger.h"
#include "score/mw/log/logging.h"
#include "score/os/unistd.h"
#include "score/mw/com/impl/com_error.h"

#include <score/assert.hpp>

#include <cstring>
#include <memory>

#ifndef SCORE_ASSERT
#define SCORE_ASSERT(condition) SCORE_LANGUAGE_FUTURECPP_ASSERT(condition)
#endif

namespace dds_gateway::service {

namespace {

// -----------------------------------------------------------------------------
// Debug diagnostics of the data path: what arrives from mw::com and what the
// serializer writes. Called only when Debug is enabled (DebugLogEnabled()).
// -----------------------------------------------------------------------------

/// Whether mw::log writes Debug lines of the default context ("DFLT", the context of the free
/// LogDebug() functions). The per-sample lines are built only then.
bool DebugLogEnabled() noexcept
{
    static score::mw::log::Logger& logger = score::mw::log::CreateLogger("DFLT");  // looked up once
    return logger.IsLogEnabled(score::mw::log::LogLevel::kDebug);
}

/// The calling thread's id from S-CORE's OS layer (the TID that ps -L and gdb show).
std::int64_t CurrentThreadId() noexcept
{
    // Default() instead of the process-wide instance(), as score/os/unistd.h asks library code to do.
    static const std::unique_ptr<score::os::Unistd> unistd = score::os::Unistd::Default();
    return unistd->gettid();
}

template <typename T>
T ReadNative(const std::uint8_t* bytes) noexcept
{
    T value{};
    std::memcpy(&value, bytes, sizeof(T));
    return value;
}

/// Appends one member's value, read at its native offset, to `stream`.
void AppendNativeValue(score::mw::log::LogStream& stream,
                       const dds::DynamicMember& member,
                       const std::uint8_t* native,
                       std::size_t native_bytes) noexcept
{
    if ((member.native_offset > native_bytes) || (member.native_size > (native_bytes - member.native_offset))) {
        stream << "(outside the sample)";
        return;
    }
    const std::uint8_t* const at = native + member.native_offset;
    switch (member.kind) {
        case dds::DataTypeKind::kBool:    stream << static_cast<std::uint64_t>(at[0]); break;
        case dds::DataTypeKind::kInt8:    stream << static_cast<std::int64_t>(ReadNative<std::int8_t>(at)); break;
        case dds::DataTypeKind::kUint8:   stream << static_cast<std::uint64_t>(at[0]); break;
        case dds::DataTypeKind::kInt16:   stream << static_cast<std::int64_t>(ReadNative<std::int16_t>(at)); break;
        case dds::DataTypeKind::kUint16:  stream << static_cast<std::uint64_t>(ReadNative<std::uint16_t>(at)); break;
        case dds::DataTypeKind::kInt32:   stream << static_cast<std::int64_t>(ReadNative<std::int32_t>(at)); break;
        case dds::DataTypeKind::kUint32:  stream << static_cast<std::uint64_t>(ReadNative<std::uint32_t>(at)); break;
        case dds::DataTypeKind::kInt64:   stream << ReadNative<std::int64_t>(at); break;
        case dds::DataTypeKind::kUint64:  stream << ReadNative<std::uint64_t>(at); break;
        case dds::DataTypeKind::kFloat32: stream << ReadNative<float>(at); break;
        case dds::DataTypeKind::kFloat64: stream << ReadNative<double>(at); break;
        default:                          stream << "(" << member.native_size << " B, not decoded)"; break;
    }
}

/// Debug: one native sample as mw::com delivered it, as bytes and as named member values.
void LogSampleFromMwcom(ServiceKey service, EventId event_id, const dds::IDataType& type, const void* native_sample) noexcept
{
    // TODO: AUTOSAR M5-2-8 (void* converted to an object pointer), the same cast as in
    // DynamicSerializer::Serialize(); mw::com delivers a generic sample as const void*.
    const auto* const native = static_cast<const std::uint8_t*>(native_sample);
    const std::size_t native_bytes = type.SizeBounds().native_bytes;
    // mw::log prints a LogRawBuffer in hex (DLT sends it as a binary argument).
    const score::mw::log::LogRawBuffer raw{static_cast<const char*>(native_sample),
                                           static_cast<score::mw::log::LogRawBuffer::size_type>(native_bytes)};
    score::mw::log::LogDebug() << "[gatewayd] From mw::com: service_id=" << service.service_id
                               << ", instance_id=" << service.instance_id << ", event_id=" << event_id
                               << ", bytes=" << native_bytes << ": " << raw;

    const auto* const dynamic = dynamic_cast<const dds::DynamicType*>(&type);
    if (dynamic == nullptr) {
        return;
    }
    auto stream = score::mw::log::LogDebug();
    stream << "[gatewayd]   decoded: service_id=" << service.service_id << ", instance_id=" << service.instance_id
           << ", event_id=" << event_id << ":";
    for (const auto& member : dynamic->Members()) {
        stream << " " << member.name << "=";
        AppendNativeValue(stream, member, native, native_bytes);
    }
}

/// Debug: the CDR that the serializer wrote for ddsd (encapsulation header included).
void LogSerializedCdr(ServiceKey service, EventId event_id, const void* cdr, std::size_t cdr_bytes) noexcept
{
    // TODO: AUTOSAR M5-2-8 (void* converted to an object pointer), as for the native sample above.
    const score::mw::log::LogRawBuffer raw{static_cast<const char*>(cdr),
                                           static_cast<score::mw::log::LogRawBuffer::size_type>(cdr_bytes)};
    score::mw::log::LogDebug() << "[gatewayd] CDR to ddsd: service_id=" << service.service_id
                               << ", instance_id=" << service.instance_id << ", event_id=" << event_id
                               << ", bytes=" << cdr_bytes << ": " << raw;
}

}  // namespace

// =============================================================================
// CallbackState Implementation (Concurrency Gatekeeper)
// =============================================================================

/**
 * @brief Attempts to admit an incoming receive callback.
 *
 * Atomically checks if the instance is currently accepting callbacks and has a valid owner.
 * If admitted, increments the in_flight counter and returns the owner pointer.
 * If closed or stopping, returns nullptr to reject entry immediately.
 *
 * @return LocalServiceInstance* Valid owner pointer if admitted, nullptr otherwise.
 */
LocalServiceInstance* LocalServiceInstance::CallbackState::TryEnter() noexcept {
    std::lock_guard<std::mutex> lock(mutex);
    if (accepting && owner != nullptr) {
        ++in_flight;
        return owner;
    }
    return nullptr;
}

/**
 * @brief Signals that an admitted callback has finished execution.
 *
 * Decrements the in_flight counter. If the counter reaches zero, wakes up any thread
 * waiting inside WaitForDrain() (e.g. during service shutdown or stop-offer).
 */
void LocalServiceInstance::CallbackState::Leave() noexcept {
    std::lock_guard<std::mutex> lock(mutex);
    SCORE_ASSERT(in_flight > 0U);
    --in_flight;
    if (in_flight == 0U) {
        drained.notify_all();
    }
}

/**
 * @brief Opens the gatekeeper, permitting incoming callbacks to enter.
 *
 * Called before receive handler registration to ensure early data notifications
 * from AUTOSAR mw::com are not rejected. Only opens if a valid owner is attached.
 */
void LocalServiceInstance::CallbackState::Open() noexcept {
    std::lock_guard<std::mutex> lock(mutex);
    if (owner != nullptr) {
        accepting = true;
    }
}

/**
 * @brief Closes the gatekeeper, immediately rejecting any future callback invocations.
 *
 * Called during shutdown or unsubscription before waiting for in-flight callbacks to drain.
 */
void LocalServiceInstance::CallbackState::Close() noexcept {
    std::lock_guard<std::mutex> lock(mutex);
    accepting = false;
}

/**
 * @brief Blocks the caller until all currently active callback threads have finished.
 *
 * Used during clean shutdown to ensure no thread is standing inside OnEvent()
 * before the proxy or instance is destroyed.
 *
 * @note Planned real-time timeout budget model (pending target profiling):
 *       - Max serialization and send duration: ~4 ms per sample
 *       - Max samples processed per callback: 8
 *       - Max scheduling delay / OS jitter: ~5 ms
 *       - Additional safety margin: ~10 ms (~50 ms total budget)
 *       Will be enforced via wait_for() once hardware benchmarks are finalized.
 */
void LocalServiceInstance::CallbackState::WaitForDrain() {
    std::unique_lock<std::mutex> lock(mutex);
    drained.wait(lock, [this] { return in_flight == 0U; });
}

/**
 * @brief Sever the connection between CallbackState and the LocalServiceInstance.
 *
 * Asserts that admission is closed and all callbacks have drained before clearing the owner pointer.
 */
void LocalServiceInstance::CallbackState::Detach() noexcept {
    std::lock_guard<std::mutex> lock(mutex);
    SCORE_ASSERT(!accepting);
    SCORE_ASSERT(in_flight == 0U);
    owner = nullptr;
}

// =============================================================================
// CallbackAdmission Implementation (RAII Callback Guard)
// =============================================================================

/**
 * @brief Constructs a CallbackAdmission guard, attempting entry into CallbackState.
 *
 * @param state Shared pointer to the instance's callback state machine.
 */
LocalServiceInstance::CallbackAdmission::CallbackAdmission(
    std::shared_ptr<CallbackState> state) noexcept
    : state_(std::move(state)) {
    if (state_) {
        owner_ = state_->TryEnter();
    }
}

/**
 * @brief Destructs the CallbackAdmission guard, safely leaving the CallbackState.
 *
 * Decrements the in_flight counter if entry was previously granted.
 */
LocalServiceInstance::CallbackAdmission::~CallbackAdmission() noexcept {
    if (state_ && owner_ != nullptr) {
        state_->Leave();
    }
}

/**
 * @brief Returns the admitted owner pointer.
 */
LocalServiceInstance* LocalServiceInstance::CallbackAdmission::Owner() const noexcept {
    return owner_;
}

/**
 * @brief Evaluates whether entry was granted.
 */
LocalServiceInstance::CallbackAdmission::operator bool() const noexcept {
    return owner_ != nullptr;
}

// =============================================================================
// ForwardAdmission Implementation (RAII Outgoing Send Guard)
// =============================================================================

/**
 * @brief Constructs a ForwardAdmission guard, checking if forwarding is enabled.
 *
 * Atomically verifies that forwarding_enabled_ is true and forwarding_closed_ is false.
 */
LocalServiceInstance::ForwardAdmission::ForwardAdmission(
    LocalServiceInstance& owner) noexcept
    : owner_(owner) {
    admitted_ = owner_.BeginForward();
}

/**
 * @brief Destructs the ForwardAdmission guard, completing an outgoing send operation.
 */
LocalServiceInstance::ForwardAdmission::~ForwardAdmission() noexcept {
    if (admitted_) {
        owner_.EndForward();
    }
}

/**
 * @brief Evaluates whether outgoing sample forwarding is currently permitted.
 */
LocalServiceInstance::ForwardAdmission::operator bool() const noexcept {
    return admitted_;
}

// =============================================================================
// LocalServiceInstance Implementation
// =============================================================================

/**
 * @brief Constructor for LocalServiceInstance.
 *
 * @param service ServiceKey identity (service_id and instance_id).
 * @param serializer Stateless dynamic CDR serializer.
 * @param transport Outbound SOCom transport to DDSD.
 * @param service_index This service's index in the transport (from ResolveService()).
 */
LocalServiceInstance::LocalServiceInstance(
    ServiceKey service,
    const dds::DynamicSerializer& serializer,
    network::SocomTransport& transport,
    network::ServiceIndex service_index)
    : service_(service),
      serializer_(serializer),
      transport_(transport),
      service_index_(service_index) {}

/**
 * @brief Destructor for LocalServiceInstance.
 *
 * Executes UnsubscribeAndDrain() to guarantee safe teardown and zero thread leaks.
 */
LocalServiceInstance::~LocalServiceInstance() noexcept {
    UnsubscribeAndDrain();
}

/**
 * @brief Initializes a local service instance before service discovery.
 *
 * Prepares the event registry, data type references, route mappings,
 * and callback state.
 *
 * Does not create or bind a GenericProxy, register receive handlers,
 * subscribe to events, or enable forwarding.
 *
 * @note All gateway-owned dynamic allocations are performed during initialization.
 *
 * @return score::Result<std::unique_ptr<LocalServiceInstance>> Initialized instance.
 */
score::Result<std::unique_ptr<LocalServiceInstance>> LocalServiceInstance::Initialize(
    const config::ServiceGroup& config,
    const dds::TypeRegistry& types,
    const dds::DynamicSerializer& serializer,
    network::SocomTransport& transport,
    network::ServiceIndex service_index) {

    auto instance = std::unique_ptr<LocalServiceInstance>(
        new LocalServiceInstance(
            config.key,
            serializer,
            transport,
            service_index));

    for (const auto& event_group : config.events) {
        const dds::IDataType* const data_type =
            types.Find(event_group.data_type_id);

        if (data_type == nullptr) {
            score::mw::log::LogFatal()
                << "[gatewayd] Unknown data_type_id '"
                << event_group.data_type_id
                << "' for event '"
                << event_group.event_name << "'";

            return score::MakeUnexpected(
                ::dds::DdsGwError::DynamicTypeNotFound);
        }

        if (event_group.route_indices.size() > 1U) {
            score::mw::log::LogWarn()
                << "[gatewayd] Event '" << event_group.event_name
                << "' has multiple routes configured (" << event_group.route_indices.size()
                << ") in service: " << config.key.service_id << "/" << config.key.instance_id
                << "; gatewayd transmits once over IPC. Multi-domain fan-out is handled by ddsd.";
        }

        EventContext ctx{};
        ctx.event_id = event_group.event_id;
        ctx.type = data_type;
        if (!event_group.route_indices.empty()) {
            ctx.routes.push_back(event_group.route_indices.front());
        } else {
            ctx.routes.push_back(0U);
        }
        if (event_group.queue_depth > 0U) {
            ctx.max_samples = event_group.queue_depth;
        }

        const auto inserted = instance->events_.emplace(
            event_group.event_id,
            std::move(ctx));

        if (!inserted.second) {
            score::mw::log::LogFatal()
                << "[gatewayd] Duplicate event_id "
                << event_group.event_id;

            return score::MakeUnexpected(
                ::dds::DdsGwError::DuplicateEventId);
        }
    }

    instance->callback_state_ = std::make_shared<CallbackState>();
    instance->callback_state_->owner = instance.get();

    return instance;
}

/**
 * @brief Binds a discovered GenericProxy to an initialized local service in a single pass.
 *
 * Validates configured events against the GenericProxy, takes ownership of the proxy,
 * and resolves corresponding event views in the preinitialized EventContext registry.
 * If an event is not provided by the skeleton or missing in internal config, a warning is logged
 * and remaining events continue binding without rolling back the service or destroying the proxy.
 *
 * @note Zero dynamic heap allocations are performed during this call.
 */
score::Result<void> LocalServiceInstance::BindProxy(
    GenericProxy&& proxy,
    const config::ServiceGroup& config) {

    // If proxy is already bound, event objects are fixed; return immediately without redundant processing
    if (proxy_.has_value()) {
        return {};
    }

    // Take ownership of the discovered proxy
    proxy_.emplace(std::move(proxy));

    auto owned_events = proxy_->GetEvents();

    for (const auto& event_group : config.events) {
        auto ctx_it = events_.find(event_group.event_id);
        if (ctx_it == events_.end()) {
            score::mw::log::LogWarn()
                << "[gatewayd] Event missing from initialized registry"
                << " | Event Name: " << event_group.event_name
                << " | Service ID: " << service_.service_id
                << " | Instance ID: " << service_.instance_id
                << " | Event ID: " << event_group.event_id;
            continue;
        }

        EventContext& ctx = ctx_it->second;

        // Already bound: retain the existing event object
        if (ctx.proxy_event != nullptr) {
            continue;
        }

        auto event_it = owned_events.find(event_group.event_name);
        if (event_it == owned_events.cend()) {
            // Limitation:
            // This event cannot be subscribed to during the current
            // discovery cycle because no EventContext exists.
            // A subsequent discovery must refresh the available events
            // before this event can be considered for subscription.
            score::mw::log::LogWarn()
                << "[gatewayd] Event unavailable in retained proxy"
                << " | Event Name: " << event_group.event_name
                << " | Service ID: " << service_.service_id
                << " | Instance ID: " << service_.instance_id
                << " | Event ID: " << event_group.event_id;
            continue;
        }

        ctx.proxy_event = &event_it->second;
    }

    return {};
}

/**
 * @brief Installs receive handlers and subscribes each event independently.
 *
 * Opens callback gatekeeper before registering handlers to prevent dropping initial samples.
 * Directly passes stable EventContext references to receive handlers.
 * If an individual event subscription fails, its error is logged, its subscribed state remains false,
 * and remaining events continue processing without rolling back the entire service.
 * Failed events will automatically be retried on subsequent re-offers.
 *
 * @return score::Result<void> Ok on success, PreconditionNotMet if preconditions not met.
 */
score::Result<void> LocalServiceInstance::Subscribe() {
    if (!callback_state_) {
        score::mw::log::LogError() << "[gatewayd] LocalServiceInstance::Subscribe: callback_state_ uninitialized";
        return score::MakeUnexpected(::dds::DdsGwError::PreconditionNotMet);
    }

    if (!proxy_.has_value()) {
        score::mw::log::LogError() << "[gatewayd] LocalServiceInstance::Subscribe: GenericProxy is not bound";
        return score::MakeUnexpected(::dds::DdsGwError::PreconditionNotMet);
    }

    // Open gatekeeper before registering handlers to prevent dropping immediate data
    callback_state_->Open();

    for (auto& [event_id, context] : events_) {
        if (context.proxy_event == nullptr) {
            score::mw::log::LogDebug()
                << "[gatewayd] LocalServiceInstance::Subscribe: proxy_event is null for event: "
                << event_id << " in service: "
                << service_.service_id << "/" << service_.instance_id;
            continue;
        }

        // Skip events that are already successfully subscribed (no redundant resubscription)
        if (context.subscribed) {
            score::mw::log::LogDebug()
                << "[gatewayd] LocalServiceInstance::Subscribe: event "
                << event_id << " in service: "
                << service_.service_id << "/" << service_.instance_id
                << " is already subscribed, skipping redundant resubscription";
            continue;
        }

        // 1. Install receive handler if not already registered
        if (!context.handler_registered) {
            std::weak_ptr<CallbackState> weak_state = callback_state_;

            auto cb_result = context.proxy_event->SetReceiveHandler(
                [weak_state, &ctx = context]() {
                    if (auto state = weak_state.lock()) {
                        CallbackAdmission admission(state);
                        if (admission) {
                            admission.Owner()->OnEvent(ctx);
                        }
                    }
                });

            if (!cb_result.has_value()) {
                score::mw::log::LogWarn()
                    << "[gatewayd] Failed to set receive handler for event "
                    << event_id << " in service: "
                    << service_.service_id << "/" << service_.instance_id
                    << " (will retry on next offer)";
                continue; // Independent event error: continue remaining events!
            }
            context.handler_registered = true;
        }

        // 2. Subscribe to event
        auto sub_result = context.proxy_event->Subscribe(context.max_samples);
        if (!sub_result.has_value()) {
            score::mw::log::LogWarn()
                << "[gatewayd] Failed to subscribe to event "
                << event_id << " in service: "
                << service_.service_id << "/" << service_.instance_id
                << " (will retry on next offer)";
            continue; // Independent event error: continue remaining events!
        }
        context.subscribed = true;
    }

    return {};
}

/**
 * @brief Resumes outgoing sample forwarding across SOCom transport.
 *
 * Called when local service is offered and DDSD data path is confirmed ready.
 */
void LocalServiceInstance::EnableForwarding() noexcept {
    std::lock_guard<std::mutex> lock(forward_mutex_);
    if (!forwarding_closed_) {
        forwarding_enabled_ = true;
    }
}

/**
 * @brief Temporarily stops admitting new outgoing forwarding operations.
 *
 * Called by LocalServiceManager on normal StopOffer.
 * Does not block, drain, unsubscribe, or destroy proxy.
 */
void LocalServiceInstance::DisableForwarding() noexcept {
    std::lock_guard<std::mutex> lock(forward_mutex_);
    forwarding_enabled_ = false;
}

/**
 * @brief Waits until all admitted outgoing forward operations have finished.
 *
 * Used when a strict forwarding drain boundary is required or during shutdown.
 *
 * @note Planned real-time timeout budget model (pending target profiling):
 *       - Max serialization and send duration: ~4 ms per sample
 *       - Max samples processed per callback: 8
 *       - Max scheduling delay / OS jitter: ~5 ms
 *       - Additional safety margin: ~10 ms (~50 ms total budget)
 *       Will be enforced via wait_for() once hardware benchmarks are finalized.
 */
void LocalServiceInstance::DrainForwarding() noexcept {
    std::unique_lock<std::mutex> lock(forward_mutex_);
    forward_drained_.wait(lock, [this] { return in_flight_forwards_ == 0U; });
}

/**
 * @brief Permanently closes the forwarding pipeline during daemon shutdown.
 */
void LocalServiceInstance::CloseForwarding() noexcept {
    std::lock_guard<std::mutex> lock(forward_mutex_);
    forwarding_closed_ = true;
    forwarding_enabled_ = false;
}

/**
 * @brief Cleans up event subscriptions and drains in-flight threads safely without data races.
 *
 * @param permanent_shutdown If true, permanently closes forwarding and detaches callback ownership.
 *                           If false (e.g. Subscribe rollback), leaves instance reusable for re-offers.
 */
void LocalServiceInstance::CleanupBinding(bool permanent_shutdown) noexcept {
    if (permanent_shutdown) {
        CloseForwarding();
    } else {
        DisableForwarding();
    }

    // 1. Close callback gatekeeper and drain active callbacks before modifying event pointers
    if (callback_state_) {
        callback_state_->Close();
        callback_state_->WaitForDrain();
    }

    // 2. Wait for admitted outgoing forwarding operations to complete
    DrainForwarding();

    // 3. Unset receive handlers and unsubscribe from AUTOSAR events
    for (auto& [event_id, context] : events_) {
        if (context.proxy_event != nullptr) {
            if (context.handler_registered) {
                const auto result = context.proxy_event->UnsetReceiveHandler();
                if (!result.has_value()) {
                    score::mw::log::LogWarn()
                        << "[gatewayd] UnsetReceiveHandler failed for event "
                        << event_id << " in service: "
                        << service_.service_id << "/" << service_.instance_id;
                }
                context.handler_registered = false;
            }
            if (context.subscribed) {
                context.proxy_event->Unsubscribe();
                context.subscribed = false;
            }
            context.proxy_event = nullptr;
        }
    }

    // 4. Detach owner pointer only on permanent shutdown
    if (permanent_shutdown && callback_state_) {
        callback_state_->Detach();
    }

    // 5. Release bound GenericProxy
    proxy_.reset();
}

/**
 * @brief Terminal shutdown operation: permanently shuts down the local service instance.
 *
 * Sequence: closes forwarding permanently, unregisters handlers, drains all in-flight
 * callbacks, and detaches callback ownership.
 *
 * @note Terminal shutdown operation: Although it resets proxy_, the instance is not returned
 *       to its original reusable state because forwarding is permanently closed and callback
 *       ownership is detached.
 */
void LocalServiceInstance::UnsubscribeAndDrain() noexcept {
    CleanupBinding(/*permanent_shutdown=*/true);
}

/**
 * @brief Returns the ServiceKey identifying this instance.
 */
ServiceKey LocalServiceInstance::Key() const noexcept {
    return service_;
}

/**
 * @brief Event receive dispatcher invoked when new AUTOSAR samples arrive.
 *
 * Runs on AUTOSAR mw::com callback thread pool while CallbackAdmission is held.
 * Directly accesses pre-allocated EventContext with O(1) performance.
 *
 * @param context Pre-allocated EventContext reference for the fired event.
 */
void LocalServiceInstance::OnEvent(const EventContext& context) noexcept {
    if (context.proxy_event == nullptr) {
        return;
    }

    // Per notification: the system call for the thread id runs only when Debug is on.
    if (DebugLogEnabled()) {
        score::mw::log::LogDebug() << "[gatewayd] Receive handler: service_id=" << service_.service_id
                                   << ", instance_id=" << service_.instance_id << ", event_id=" << context.event_id
                                   << ", tid=" << CurrentThreadId();
    }

    auto get_samples_result = context.proxy_event->GetNewSamples(
        [this, &context](auto sample_ptr) {
            if (sample_ptr) {
                // Before forwarding: shows what mw::com delivered, also while ddsd is absent.
                if ((context.type != nullptr) && DebugLogEnabled()) {
                    LogSampleFromMwcom(service_, context.event_id, *context.type, sample_ptr.get());
                }
                auto forward_res = ForwardSample(context, sample_ptr.get());
                if (!forward_res.has_value()) {
                    score::mw::log::LogWarn()
                        << "[gatewayd] Sample forward dropped or failed for event "
                        << context.event_id << " in service: "
                        << service_.service_id << "/" << service_.instance_id;
                }
            }
        },
        context.max_samples);

    if (!get_samples_result.has_value()) {
        const auto error = get_samples_result.error();
        if (error == score::mw::com::impl::ComErrc::kNotSubscribed) {
            // Expected during subscription transitions / StopOffer
            return;
        }
        if (error == score::mw::com::impl::ComErrc::kMaxSamplesReached) {
            score::mw::log::LogInfo()
                << "[gatewayd] GetNewSamples: max samples reached for event "
                << context.event_id << " in service: "
                << service_.service_id << "/" << service_.instance_id;
            return;
        }
        score::mw::log::LogWarn()
            << "[gatewayd] GetNewSamples failed for event "
            << context.event_id << " in service: "
            << service_.service_id << "/" << service_.instance_id
            << ": " << error.Message();
    }
}

/**
 * @brief Serializes and forwards one native sample to DDSD via SOCom shared memory.
 *
 * 1. Holds ForwardAdmission guard.
 * 2. If forwarding is paused (StopOffer/disconnect), drops sample cleanly.
 * 3. Allocates a SOCom slot (transport_.Allocate()), serializes the CDR directly into it
 *    behind the 12-byte MessageHeader, and publishes it (transport_.SendSample()).
 *
 * @param context Pre-calculated EventContext containing data type and routes.
 * @param native_sample Pointer to the raw native C++ struct in memory.
 * @return score::Result<void> Ok on success, NullPointerArgument on null arguments, or
 *         the Allocate(), Serialize() or SendSample() error.
 */
score::Result<void> LocalServiceInstance::ForwardSample(
    const EventContext& context,
    const void* native_sample) {

    if (native_sample == nullptr || context.type == nullptr) {
        score::mw::log::LogError() << "[gatewayd] ForwardSample: invalid null sample or data type";
        return score::MakeUnexpected(::dds::DdsGwError::NullPointerArgument);
    }

    ForwardAdmission admission(*this);
    if (!admission) {
        return {};
    }

    // Note on Route Multiplicity and Gateway Daemon Architecture:
    // In gatewayd, each local event context is unique per service and maps to a single
    // unique route (context.routes contains only one entry), so each sample is sent ONCE.
    // The MessageHeader that SendSample() writes routes strictly by
    // (provider_id, service_id, instance_id, event_id); no route travels over IPC.
    //
    // The std::vector<RouteIndex> representation is retained for data-model alignment with
    // DDSD (Data Distribution Service Daemon), where the same event may be distributed
    // across multiple DDS domain IDs in future deployments. In gatewayd, fan-out is not
    // performed over IPC to prevent duplicate message transmission; any multi-domain fan-out
    // is handled downstream by DDSD on its DDS DataWriters.

    // 1. A slot of this service's SOCom pool: [12-byte MessageHeader][CDR capacity].
    auto allocated = transport_.Allocate(service_index_, context.event_id);
    if (!allocated.has_value()) {
        // Normal backpressure (pool full) or no subscriber yet; the transport rate-limits its log.
        return score::Unexpected{allocated.error()};
    }
    network::TransportSender::Sample sample = std::move(allocated).value();

    // 2. Serialize directly into the slot, behind the header (zero intermediate copy).
    const auto cdr_area = sample.wdata().subspan(network::kMessageHeaderBytes);
    // TODO: reinterpret_cast is flagged by the S-CORE cast rules (AUTOSAR A5-2-4). SOCom
    // memory is std::byte, the serializer takes std::uint8_t; one of them must change.
    auto* const cdr_destination = reinterpret_cast<std::uint8_t*>(cdr_area.data());
    const auto written = serializer_.Serialize(
        native_sample,
        context.type->SizeBounds().native_bytes,
        *context.type,
        cdr_destination,
        cdr_area.size());
    if (!written.has_value()) {
        score::mw::log::LogWarn()
            << "[gatewayd] Serialize failed for event "
            << context.event_id << " in service: " << service_.service_id << "/" << service_.instance_id
            << ": " << written.error().Message();
        return score::Unexpected{written.error()};
    }
    if (DebugLogEnabled()) {
        LogSerializedCdr(service_, context.event_id, cdr_destination, written.value());
    }

    // 3. The transport writes the MessageHeader, shrinks the slot to the used size and publishes.
    auto send_result = transport_.SendSample(
        service_index_, context.event_id, std::move(sample), written.value());
    if (!send_result.has_value()) {
        score::mw::log::LogWarn()
            << "[gatewayd] SendSample failed for event "
            << context.event_id << " in service: " << service_.service_id << "/" << service_.instance_id
            << ": " << send_result.error().Message();
        return send_result;
    }

    return {};
}

/**
 * @brief Attempts to begin an outgoing forward operation.
 *
 * @return true if forwarding is enabled and not closed, false otherwise.
 */
bool LocalServiceInstance::BeginForward() noexcept {
    std::lock_guard<std::mutex> lock(forward_mutex_);
    if (forwarding_enabled_ && !forwarding_closed_) {
        ++in_flight_forwards_;
        return true;
    }
    return false;
}

/**
 * @brief Concludes an outgoing forward operation, decrementing in-flight counter.
 */
void LocalServiceInstance::EndForward() noexcept {
    std::lock_guard<std::mutex> lock(forward_mutex_);
    SCORE_ASSERT(in_flight_forwards_ > 0U);
    --in_flight_forwards_;
    if (in_flight_forwards_ == 0U) {
        forward_drained_.notify_all();
    }
}

} // namespace dds_gateway::service
