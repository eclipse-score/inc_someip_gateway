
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

#ifndef DDS_GATEWAY_GATEWAYD_LOCAL_SERVICE_INSTANCE_H
#define DDS_GATEWAY_GATEWAYD_LOCAL_SERVICE_INSTANCE_H

#include "score/dds_gateway/include/configparser/Config.h"
#include "score/dds_gateway/include/types/GatewayTypes.h"

#include "score/dds_gateway/include/types/IDataType.h"
#include "score/dds_gateway/include/types/TypeRegistry.h"
#include "score/dds_gateway/include/gatewayd/serialization/DynamicSerializer.h"
#include "score/dds_gateway/include/network/SocomTransport.h"

#include "score/mw/com/impl/generic_proxy.h"
#include "score/mw/com/impl/generic_proxy_event.h"
#include "score/result/result.h"

#include <condition_variable>
#include <cstddef>
#include <map>
#include <memory>
#include <mutex>
#include <vector>
#include <optional>

namespace dds_gateway::service {

/**
 * @brief One persistent local mw::com proxy.
 *
 * Owns the GenericProxy and all event contexts.
 *
 * Normal StopOffer:
 *   Disable forwarding and drain existing sends.
 *   Keep proxy, receive handlers and subscriptions.
 *
 * Subsequent OfferService:
 *   Enable forwarding on the existing proxy.
 *
 * Final shutdown:
 *   Permanently close forwarding, remove receive
 *   handlers, drain callbacks and destroy the proxy.
 *
 * This lifecycle requires the installed mw::com
 * binding to preserve proxy/subscription validity
 * across StopOffer/OfferService.
 */
class LocalServiceInstance final {
public:
    using GenericProxy =
        score::mw::com::impl::GenericProxy;

    using ProxyEvent =
        score::mw::com::impl::GenericProxyEvent;

    /**
 * @brief Initialize a local service instance before service discovery.
 *
 * Prepares all gateway-owned resources required for the configured
 * local service.
 *
 * For each configured event:
 * - Resolve IDataType from TypeRegistry.
 * - Create the EventContext.
 * - Copy the configured destination route indices.
 * - Prepare subscription metadata.
 *
 * Also allocates the CallbackState used for receive-handler
 * lifetime protection.
 *
 * This operation does not:
 * - Create or bind a GenericProxy.
 * - Register receive handlers.
 * - Subscribe to mw::com events.
 * - Enable forwarding.
 *
 * All gateway-owned event registry and callback-state allocations
 * are performed during this initialization phase.
 *
 * @param config Configured local service and its events.
 * @param types Registry containing compiled data types.
 * @param serializer Serializer used for outgoing event samples.
 * @param transport SOCom transport used to communicate with ddsd.
 * @param service_index This service's index in the transport, resolved
 *        once with transport.ResolveService(); every send uses it.
 *
 * @return Initialized instance or an initialization error.
 *
 * @note The returned instance must remain at a stable address
 *       while receive callbacks are registered.
 * @note The referenced TypeRegistry, serializer, and transport
 *       must remain valid for the required lifetime.
 */
static score::Result<std::unique_ptr<LocalServiceInstance>> Initialize(
    const config::ServiceGroup& config,
    const dds::TypeRegistry& types,
    const dds::DynamicSerializer& serializer,
    network::SocomTransport& transport,
    network::ServiceIndex service_index);

/**
 * @brief Bind a discovered GenericProxy to an initialized instance.
 *
 * Called after mw::com service discovery and successful creation
 * of a GenericProxy.
 *
 * This operation:
 * - Validates that all configured events exist in the proxy.
 * - Transfers ownership of the GenericProxy to this instance.
 * - Resolves GenericProxyEvent pointers for existing EventContexts.
 * - Initializes the event binding state.
 *
 * This operation does not:
 * - Allocate or recreate EventContext objects.
 * - Copy destination route indices.
 * - Resolve data types again.
 * - Register receive handlers or subscribe.
 * - Enable forwarding.
 *
 * @param proxy Discovered GenericProxy to be owned by this instance.
 * @param config Configured service used to match event names and IDs.
 *
 * @return Success or a proxy-binding error.
 *
 * @pre Initialize() completed successfully.
 * @pre No GenericProxy is already bound.
 * @pre No receive callbacks are active.
 *
 * @post On success, the configured EventContexts reference
 *       their corresponding GenericProxyEvent objects.
 *
 * @note The manager must serialize proxy binding and other
 *       lifecycle operations.
 * @note The proxy must provide stable event-object addresses
 *       for the duration of its binding.
 */
score::Result<void> BindProxy(
    GenericProxy&& proxy,
    const config::ServiceGroup& config);

    /**
     * @brief Whether a GenericProxy has already been bound to this instance.
     */
    [[nodiscard]] bool HasBoundProxy() const noexcept {
        return proxy_.has_value();
    }


    ~LocalServiceInstance() noexcept;

    LocalServiceInstance(
        const LocalServiceInstance&) = delete;

    LocalServiceInstance& operator=(
        const LocalServiceInstance&) = delete;

    LocalServiceInstance(
        LocalServiceInstance&&) = delete;

    LocalServiceInstance& operator=(
        LocalServiceInstance&&) = delete;

    /**
     * @brief Install receive handlers and subscribe each event independently.
     *
     * Processes each configured event independently:
     * - Events already subscribed (subscribed == true) are skipped without error.
     * - Events not yet subscribed attempt handler registration and subscription.
     * - If an individual event fails, its error is logged, its subscribed state remains false,
     *   and remaining events continue processing without rolling back the entire service.
     * - Any failed events will automatically be retried on subsequent re-offers.
     *
     * Leaves forwarding disabled.
     */
    score::Result<void> Subscribe();

    /**
     * @brief Enable outgoing forwarding for an offered service.
     *
     * Called by LocalServiceManager after initial subscription
     * or a subsequent valid OfferService.
     *
     * Does not recreate GenericProxy or subscribe again.
     *
     * Has no effect after CloseForwarding().
     *
     * @pre GenericProxy is bound and events are subscribed.
     */
    void EnableForwarding() noexcept;

    /**
     * @brief Temporarily reject new outgoing forwarding operations.
     *
     * Called by LocalServiceManager on normal StopOffer.
     *
     * Already-admitted forwarding operations may finish.
     * Does not block, unsubscribe, remove handlers, or
     * destroy the GenericProxy.
     *
     * A subsequent EnableForwarding() may resume forwarding.
     */
    void DisableForwarding() noexcept;
    
    /**
     * @brief Wait until all admitted outgoing operations finish.
     *
     * Used when a strict forwarding boundary is required
     * or during final shutdown.
     *
     * @note Planned real-time timeout budget model (pending target profiling):
     *       - Max serialization and send duration: ~4 ms per sample
     *       - Max samples processed per callback: 8
     *       - Max scheduling delay / OS jitter: ~5 ms
     *       - Additional safety margin: ~10 ms (~50 ms total budget)
     *       Will be enforced via wait_for() once hardware benchmarks are finalized.
     *
     * @pre Forwarding has already been disabled or closed.
     * @pre No other thread can re-enable forwarding during the wait.
     * @pre Caller is not itself holding a ForwardAdmission.
     */
    void DrainForwarding() noexcept;

    /**
     * @brief Permanently reject new outgoing operations.
     *
     * Called during final shutdown.
     *
     * Does not wait for active operations or remove handlers.
     * EnableForwarding() cannot reverse this operation.
     */
    void CloseForwarding() noexcept;

    /**
     * @brief Terminal shutdown operation: remove event handlers, unsubscribe and drain callbacks.
     *
     * Called during final shutdown, after outgoing forwarding has been closed and drained.
     * Prevents new receive-callback admission, unregisters handlers, waits for admitted callbacks,
     * and detaches callback ownership.
     *
     * @note Terminal shutdown operation: Although it resets proxy_, the instance is not returned
     *       to its original reusable state because forwarding is permanently closed and callback
     *       ownership is detached.
     *
     * Must not execute from a receive callback being drained.
     */
    void UnsubscribeAndDrain() noexcept;

    ServiceKey Key() const noexcept;

private:
    friend class LocalServiceInstanceTest;

    /**
     * @brief Stable metadata for one event.
     *
     * Created before Subscribe().
     *
     * No datatype lookup is required during
     * subsequent sample forwarding.
     */
    struct EventContext final {
        EventId event_id{};

        // Borrowed from the runtime TypeRegistry.
        const dds::IDataType* type{nullptr};

        // Destination routes copied during Initialize().
        // In gatewayd, each event maps to a single route. The std::vector representation
        // is retained for data-model alignment with DDSD multi-domain routing.
        std::vector<RouteIndex> routes;

        // Borrowed from the retained GenericProxy.
        ProxyEvent* proxy_event{nullptr};

        std::size_t max_samples{1U};

        bool handler_registered{false};
        bool subscribed{false};
    };

    /**
     * @brief Shared lifetime protection for callbacks.
     *
     * Every installed receive handler retains
     * shared ownership of this state.
     *
     * A callback may access owner only after
     * successful TryEnter().
     *
     * Close() prevents new admissions.
     * WaitForDrain() waits for existing callbacks.
     * Detach() clears owner after draining.
     *
     * This state protects callback lifetime,
     * not service availability.
     */
    struct CallbackState final {
        std::mutex mutex;
        std::condition_variable drained;

        LocalServiceInstance* owner{nullptr};

        bool accepting{false};
        std::size_t in_flight{0U};

        LocalServiceInstance* TryEnter() noexcept;

        void Leave() noexcept;

        void Open() noexcept;

        void Close() noexcept;

        /**
         * @brief Blocks caller until all active callback threads finish.
         *
         * @note Planned real-time timeout budget model (pending target profiling):
         *       - Max serialization and send duration: ~4 ms per sample
         *       - Max samples processed per callback: 8
         *       - Max scheduling delay / OS jitter: ~5 ms
         *       - Additional safety margin: ~10 ms (~50 ms total budget)
         *       Will be enforced via wait_for() once hardware benchmarks are finalized.
         */
        void WaitForDrain();

        void Detach() noexcept;
    };

    /**
     * @brief RAII receive-callback admission.
     *
     * Successfully admitted callbacks increment
     * CallbackState::in_flight.
     *
     * Destruction decrements that counter.
     */
    class CallbackAdmission final {
    public:
        explicit CallbackAdmission(
            std::shared_ptr<CallbackState> state)
            noexcept;

        ~CallbackAdmission() noexcept;

        CallbackAdmission(
            const CallbackAdmission&) = delete;

        CallbackAdmission& operator=(
            const CallbackAdmission&) = delete;

        CallbackAdmission(
            CallbackAdmission&&) = delete;

        CallbackAdmission& operator=(
            CallbackAdmission&&) = delete;

        LocalServiceInstance* Owner()
            const noexcept;

        explicit operator bool()
            const noexcept;

    private:
        std::shared_ptr<CallbackState> state_;

        LocalServiceInstance* owner_{nullptr};
    };

    /**
     * @brief RAII admission for an outgoing send.
     *
     * Admission succeeds only when:
     *
     * forwarding_enabled_ == true
     * forwarding_closed_ == false
     *
     * Successful admission increments
     * in_flight_forwards_.
     *
     * Destruction decrements the counter.
     */
    class ForwardAdmission final {
    public:
        explicit ForwardAdmission(
            LocalServiceInstance& owner) noexcept;

        ~ForwardAdmission() noexcept;

        ForwardAdmission(
            const ForwardAdmission&) = delete;

        ForwardAdmission& operator=(
            const ForwardAdmission&) = delete;

        ForwardAdmission(
            ForwardAdmission&&) = delete;

        ForwardAdmission& operator=(
            ForwardAdmission&&) = delete;

        explicit operator bool()
            const noexcept;

    private:
        LocalServiceInstance& owner_;

        bool admitted_{false};
    };

    LocalServiceInstance(
        ServiceKey  service,
        const dds::DynamicSerializer& serializer,
        network::SocomTransport& transport,
        network::ServiceIndex service_index);

    /**
     * @brief Process one receive notification.
     *
     * Called only while CallbackAdmission is held.
     *
     * Directly uses the pre-allocated EventContext
     * without performing map lookups and invokes GetNewSamples().
     *
     * Normal service-unavailable receive errors
     * are handled without destroying the proxy.
     */
    void OnEvent(const EventContext& context) noexcept;

    /**
     * @brief Serialize one native sample to SOCom.
     *
     * Uses the resolved IDataType and configured
     * destination routes.
     *
     * Prefer direct serialization into the
     * writable SOCom message buffer.
     */
    score::Result<void> ForwardSample(
        const EventContext& context,
        const void* native_sample);

    bool BeginForward() noexcept;

    void EndForward() noexcept;

    void CleanupBinding(bool permanent_shutdown) noexcept;

    ServiceKey service_{};

    const dds::DynamicSerializer& serializer_;

    network::SocomTransport& transport_;

    // This service's index in the transport's resource table.
    network::ServiceIndex service_index_{network::kInvalidServiceIndex};

    // Owns the GenericProxyEvent objects.
    std::optional<GenericProxy> proxy_;

    // Contexts remain stable while callbacks exist.
    std::map<EventId, EventContext> events_;

    // Shared by the installed receive handlers.
    std::shared_ptr<CallbackState> callback_state_;

    // Protects forwarding admission and drain.
    std::mutex forward_mutex_;

    std::condition_variable forward_drained_;

    // Temporary operational state.
    bool forwarding_enabled_{false};

    // Permanent shutdown state.
    bool forwarding_closed_{false};

    // Number of admitted outgoing operations.
    std::size_t in_flight_forwards_{0U};
};

} // namespace dds_gateway::service

#endif // DDS_GATEWAY_GATEWAYD_LOCAL_SERVICE_INSTANCE_H
