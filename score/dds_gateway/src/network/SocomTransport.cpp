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
// SOCom + Gateway IPC binding transport between gatewayd and ddsd (v2 interfaces).
//
// Implemented in slices:
//   1. resource table: Create(), PrepareStorage(), ResolveService(), MaxPayloadBytes()
//   2. SOCom objects and the link: runtime, binding, connectors, Start(), link up/down, the
//      callback door and the teardown order (StopIngressAndDrain(), ReleaseResources(),
//      StopAndDrain(), destructor)
//   3. availability: SendAvailability(), the peer's availability handler, the send door
//   4. data: Allocate(), SendSample(), subscription, the peer's data handler
//   5. shutdown hardening: calls from inside a callback, a real crash test, stress runs

#include "score/dds_gateway/include/network/SocomTransport.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <random>
#include <score/gateway_ipc_binding/gateway_ipc_binding_client.hpp>
#include <score/gateway_ipc_binding/gateway_ipc_binding_mw_com.hpp>
#include <score/gateway_ipc_binding/gateway_ipc_binding_server.hpp>
#include <score/socom/client_connector.hpp>
#include <score/socom/error.hpp>
#include <score/socom/runtime.hpp>
#include <score/socom/server_connector.hpp>
#include <score/socom/service_interface_definition.hpp>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "score/assert.hpp"
#include "score/dds_gateway/include/configparser/Config.h"
#include "score/dds_gateway/include/error/DdsGwError.h"
#include "score/json/json_parser.h"
#include "score/mw/com/impl/generic_proxy.h"
#include "score/mw/com/impl/generic_skeleton.h"
#include "score/mw/com/runtime.h"
#include "score/mw/log/logging.h"

namespace dds_gateway::network {
namespace {

namespace gib = score::gateway_ipc_binding;
namespace socom = score::socom;
using ::dds::DdsGwError;

namespace ipc = gib::mw_com;

// -----------------------------------------------------------------------------------------------
// Sizes and limits. Every one is checked once, at startup, so a configuration that the libraries
// below cannot carry fails with a clear error instead of failing later without one.
// -----------------------------------------------------------------------------------------------

/// Every slot starts at a multiple of 8 bytes in its pool, so 8-byte CDR members of the next
/// slot stay naturally aligned.
constexpr std::size_t kSlotAlignment = 8U;
static_assert((kSlotAlignment & (kSlotAlignment - 1U)) == 0U,
              "AlignUp() needs a power-of-two alignment");

// SOCom service naming:
//
// Both daemons derive identical service names from
// the configured service identities.
//
// Interface: one per communication direction.
//
// Instance: one per configured application service
// ("<provider>_<service>_<instance>").
//
// Process-level connection monitoring is independent
// of application service names.

constexpr const char kGatewaydToDdsd[] = "dds_gw.gatewayd_to_ddsd";
constexpr const char kDdsdToGatewayd[] = "dds_gw.ddsd_to_gatewayd";

/// Native data event index; control uses its own shared service.
constexpr socom::Event_id kDataEventId = 0U;

// -----------------------------------------------------------------------------------------------
// What runs on this thread. Each mark names the transport, because one process may hold two
// transports (the loopback tests): a callback of one may call the other.
//
// 1. Inside any callback of a transport: its shutdown steps wait until no callback of it runs,
//    so called from one, they would wait for themselves forever (see RequireOutsideOwnCallback()).
// 2. Inside its data handler: the binding delivers data while holding its own (recursive) lock. A
//    sender thread takes a service's data_mutex first and the binding's lock second (inside
//    SOCom). If the data handler took a service lock, two threads would take the same two locks in
//    opposite order: a deadlock whenever they meet. So Allocate(), SendSample() and
//    SendAvailability() refuse to run there.
// -----------------------------------------------------------------------------------------------

thread_local const SocomTransport* t_callback_transport{nullptr};
thread_local const SocomTransport* t_data_handler_transport{nullptr};

/// Marks the current thread as running `transport`'s data handler, for the scope of this object.
class DataHandlerScope final {
   public:
    explicit DataHandlerScope(const SocomTransport& transport) noexcept
        : previous_{t_data_handler_transport} {
        t_data_handler_transport = &transport;
    }
    ~DataHandlerScope() noexcept { t_data_handler_transport = previous_; }
    DataHandlerScope(const DataHandlerScope&) = delete;
    DataHandlerScope& operator=(const DataHandlerScope&) = delete;

   private:
    const SocomTransport* const previous_;
};

/// The shutdown steps (and the destructor) wait until no callback of `transport` runs. Called
/// from inside one of them, they would wait for themselves forever. That is a programming error:
/// the process stops with a message instead of hanging without one.
void RequireOutsideOwnCallback(const SocomTransport& transport,
                               std::string_view function) noexcept {
    const bool inside_own_callback = (t_callback_transport == &transport);
    if (inside_own_callback) {
        score::mw::log::LogFatal()
            << "[transport] " << function
            << " was called from inside one of the transport's own callbacks: it would wait "
               "for itself forever. Call it from another thread.";
    }
    SCORE_LANGUAGE_FUTURECPP_PRECONDITION_PRD_MESSAGE(
        !inside_own_callback, "SocomTransport shutdown called from its own callback");
}

/// Logs `reason` and returns it as a gateway error. `reason` must be a string literal: the error
/// keeps a view of it. The result converts to every score::Result<T>.
score::Unexpected Reject(DdsGwError code, const char* reason) noexcept {
    score::mw::log::LogError() << "[transport] " << std::string_view{reason};
    return score::MakeUnexpected(code, reason);
}

bool CheckedAdd(std::size_t a, std::size_t b, std::size_t& sum) noexcept {
    if (a > (std::numeric_limits<std::size_t>::max() - b)) {
        return false;
    }
    sum = a + b;
    return true;
}

bool CheckedMultiply(std::size_t a, std::size_t b, std::size_t& product) noexcept {
    if ((a != 0U) && (b > (std::numeric_limits<std::size_t>::max() / a))) {
        return false;
    }
    product = a * b;
    return true;
}

/// Rounds `value` up to a multiple of `alignment` (a power of two).
bool AlignUp(std::size_t value, std::size_t alignment, std::size_t& aligned) noexcept {
    std::size_t padded{0U};
    if (!CheckedAdd(value, alignment - 1U, padded)) {
        return false;
    }
    aligned = padded & ~(alignment - 1U);
    return true;
}

/// gatewayd publishes mw::com -> DDS (server connector, real pool) and receives DDS -> mw::com;
/// ddsd does the opposite.
bool IsPublisher(TransportRole role, TransportDirection direction) noexcept {
    return (role == TransportRole::kGatewayd) == (direction == TransportDirection::kMwcomToDds);
}

std::string_view RoleName(TransportRole role) noexcept {
    return (role == TransportRole::kGatewayd) ? std::string_view{"gatewayd"}
                                              : std::string_view{"ddsd"};
}

std::string_view DirectionName(TransportDirection direction) noexcept {
    return (direction == TransportDirection::kMwcomToDds) ? std::string_view{"mw::com->DDS"}
                                                          : std::string_view{"DDS->mw::com"};
}

socom::Service_interface_identifier DirectionInterface(TransportDirection direction) noexcept {
    return {(direction == TransportDirection::kMwcomToDds) ? kGatewaydToDdsd : kDdsdToGatewayd,
            socom::LiteralTag{},
            {1U, 0U}};
}

// Shared control services are distinct from the per-route Data services.
socom::Service_interface_identifier ControlInterface() noexcept {
    return {"dds_gw.availability_control", socom::LiteralTag{}, {1U, 0U}};
}

struct AvailabilityControl {
    MessageHeader header{};
    std::uint64_t token{0U};
    std::uint32_t operation{0U};
    std::uint32_t reserved{0U};
};
static_assert(sizeof(AvailabilityControl) == 32U);
constexpr std::size_t kSnapshotBytes = sizeof(AvailabilityControl);

// TODO: Introduce configurable control-plane timing policy.
//
// Configure and validate:
// - Heartbeat transmission interval.
// - Peer communication timeout.
// - Control allocation retry interval.
// - Availability acknowledgement timeout.
// - Maximum availability retry count.
//
// Derive timing values from system requirements and measured
// worst-case scheduling and communication latency.
//
// Reject invalid timing combinations during initialization.
// Keep timing configuration immutable during normal operation.
constexpr auto kHeartbeatInterval = std::chrono::milliseconds{100};
constexpr auto kPeerTimeout = std::chrono::milliseconds{500};

// Native heartbeat deployment is private to the gateway, not integrator configuration.
namespace mw = score::mw::com::impl;
struct HeartbeatSample {
    std::uint64_t session;
    std::uint64_t sequence;
};

static_assert(sizeof(HeartbeatSample) == 16U);
constexpr const char* kHeartbeatNames[]{"bridged_dds_gw_heartbeat_g2d",
                                        "bridged_dds_gw_heartbeat_d2g"};

score::Result<void> RegisterHeartbeatDeployment() {
    score::json::List types{};
    score::json::List instances{};

    for (std::uint16_t i = 0U; i < 2U; ++i) {
        const std::string name{kHeartbeatNames[i]};

        auto spec = mw::InstanceSpecifier::Create(std::string{name});

        if (!spec.has_value()) {
            return score::Unexpected{spec.error()};
        }

        auto ids = score::mw::com::runtime::ResolveInstanceIDs(spec.value());

        if (ids.has_value() && !ids.value().empty()) {
            continue;
        }

        // Service type version.
        score::json::Object type_version{};

        type_version["major"] = std::uint32_t{1U};
        type_version["minor"] = std::uint32_t{0U};

        // Service type event.
        score::json::Object event{};

        event["eventName"] = std::string{"Heartbeat"};
        event["eventId"] = std::uint16_t{1U};

        score::json::List events{};
        events.emplace_back(std::move(event));

        // Service type binding.
        score::json::Object binding{};

        binding["binding"] = std::string{"SHM"};
        binding["serviceId"] = static_cast<std::uint16_t>(0xC402U + i);
        binding["events"] = std::move(events);

        score::json::List bindings{};
        bindings.emplace_back(std::move(binding));

        // Service type configuration.
        score::json::Object type{};

        type["serviceTypeName"] = name;
        type["version"] = std::move(type_version);
        type["bindings"] = std::move(bindings);

        types.emplace_back(std::move(type));

        // Service instance event deployment.
        score::json::Object deployed_event{};

        deployed_event["eventName"] = std::string{"Heartbeat"};
        deployed_event["numberOfSampleSlots"] = std::uint16_t{4U};
        deployed_event["maxSubscribers"] = std::uint8_t{1U};

        score::json::List deployed_events{};
        deployed_events.emplace_back(std::move(deployed_event));

        // Service instance binding deployment.
        score::json::Object deployment{};

        deployment["instanceId"] = std::uint16_t{1U};
        deployment["asil-level"] = std::string{"QM"};
        deployment["binding"] = std::string{"SHM"};
        deployment["events"] = std::move(deployed_events);

        score::json::List deployments{};
        deployments.emplace_back(std::move(deployment));

        // Service instance version.
        // A separate object is required because
        // score::json::Any is move-only.
        score::json::Object instance_version{};

        instance_version["major"] = std::uint32_t{1U};
        instance_version["minor"] = std::uint32_t{0U};

        // Service instance configuration.
        score::json::Object instance{};

        instance["instanceSpecifier"] = name;
        instance["serviceTypeName"] = name;
        instance["version"] = std::move(instance_version);
        instance["instances"] = std::move(deployments);

        instances.emplace_back(std::move(instance));
    }

    // Both heartbeat services are already registered.
    if (types.empty()) {
        return {};
    }

    // Register the heartbeat deployment with mw::com.
    score::json::Object config{};

    config["serviceTypes"] = std::move(types);
    config["serviceInstances"] = std::move(instances);

    return score::mw::com::runtime::AddConfiguration(score::json::Any{std::move(config)});
}

/// "<provider>_<service>_<instance>": a service's SOCom instance name and the end of its
/// shared-memory names.
std::string InstanceName(const SdKey& key) {
    return std::to_string(key.provider_id) + '_' + std::to_string(key.service_id) + '_' +
           std::to_string(key.instance_id);
}

/// SOCom delivers std::byte; the gateway's ByteView holds std::uint8_t. Both are byte types, so
/// the same memory may be read through either pointer.
// TODO: AUTOSAR M5-2-8 (void* converted to an object pointer). The architect prefers this form to
// reinterpret_cast (A5-2-4); remove it when ByteView, or the new SOCom API, uses std::byte.
const std::uint8_t* AsUint8(const std::byte* bytes) noexcept {
    return static_cast<const std::uint8_t*>(static_cast<const void*>(bytes));
}

/// Two SOCom events per connector and no methods: the application event id travels in the
/// MessageHeader.
socom::Server_service_interface_definition EventServerDefinition(TransportDirection direction) {
    return socom::Server_service_interface_definition{
        DirectionInterface(direction), socom::to_num_of_methods(0), socom::to_num_of_events(1)};
}

/// Callbacks of a server connector that only publishes events. SOCom calls every callback
/// without checking it, so each one must exist even when it has nothing to do.
socom::Disabled_server_connector::Callbacks EventServerCallbacks() {
    socom::Disabled_server_connector::Callbacks callbacks{};
    callbacks.on_method_call =
        [](socom::Enabled_server_connector&, socom::Method_id, socom::Payload,
           socom::Method_call_reply_data_opt) noexcept -> socom::Method_invocation::Uptr {
        return nullptr;
    };
    callbacks.on_event_subscription_change = [](socom::Enabled_server_connector&, socom::Event_id,
                                                socom::Event_state) noexcept {};
    callbacks.on_event_update_request = [](socom::Enabled_server_connector&,
                                           socom::Event_id) noexcept {};
    callbacks.on_method_call_payload_allocate =
        [](socom::Enabled_server_connector&,
           socom::Method_id) noexcept -> score::Result<socom::Writable_payload> {
        return score::MakeUnexpected(socom::Error::runtime_error_request_rejected);
    };
    return callbacks;
}

/// Callbacks of a client connector that ignore everything; the caller replaces the ones it needs.
socom::Client_connector::Callbacks IgnoringClientCallbacks() {
    socom::Client_connector::Callbacks callbacks{};
    callbacks.on_service_state_change =
        [](const socom::Client_connector&, socom::Service_state,
           const socom::Server_service_interface_definition&) noexcept {};
    callbacks.on_event_update = [](const socom::Client_connector&, socom::Event_id,
                                   socom::Payload) noexcept {};
    callbacks.on_event_requested_update = [](const socom::Client_connector&, socom::Event_id,
                                             socom::Payload) noexcept {};
    callbacks.on_event_payload_allocate =
        [](const socom::Client_connector&,
           socom::Event_id) noexcept -> score::Result<socom::Writable_payload> {
        return score::MakeUnexpected(socom::Error::runtime_error_request_rejected);
    };
    return callbacks;
}

/// Handlers are frozen at Start(): callbacks then call them without a lock and without a copy,
/// which is safe only while nobody can replace them.
template <typename Handler>
void RegisterHandler(Handler& registered, Handler handler, bool frozen) noexcept {
    if (frozen) {
        score::mw::log::LogWarn() << "[transport] a handler registered after Start() is ignored";
        return;
    }
    registered = std::move(handler);
}

}  // namespace

/**
 * @brief Private implementation of the SOCom transport.
 *
 * Owns the SOCom runtime, configured service resources,
 * data connectors and control-channel connectors.
 *
 * During PrepareStorage():
 * - All configured services are identified from ParsedConfig.
 * - Maximum CDR payload sizes are obtained using TypeRegistry.
 * - Shared-memory capacities are calculated.
 * - SOCom connectors and shared-memory resources are prepared.
 * - Each service is assigned a stable ServiceIndex.
 *
 * At runtime:
 * - SendSample() uses ServiceIndex for direct resource access.
 * - MaxPayloadBytes() returns the selected service's CDR limit.
 * - No service-key lookup is required for these operations.
 *
 * The resource table is immutable in size and ordering after
 * successful preparation and until terminal resource release.
 *
 * @note ServiceIndex values are local to this transport instance
 *       and must never be transmitted over SOCom.
 *
 * @note All active sends and callbacks must be drained before
 *       destroying the connectors or clearing the resource table.
 *
 * @note Members are declared in creation order: each object is
 *       used by the ones declared after it. DestroySocomObjects()
 *       destroys them in reverse order, while the transport's
 *       handlers and mutexes still exist.
 */
struct SocomTransport::Impl {
    /**
     * @brief One configured event of a service.
     *
     * Stored so that Allocate() can check that an event belongs
     * to the service, and SendSample() can check the CDR size
     * against this event's own bound (not only the largest bound
     * of the whole service).
     */
    struct EventEntry final {
        service::EventId id{};
        std::size_t max_cdr_bytes{0U};
    };

    /**
     * @brief Preconfigured resources for one service instance.
     *
     * During initialization, a resource is identified by:
     *
     *   (TransportDirection, SdKey)
     *
     * During runtime, the same resource is accessed using:
     *
     *   resources[ServiceIndex]
     *
     * One resource is created for each configured service
     * instance and communication direction.
     *
     * Multiple events belonging to the same service instance
     * share the same SOCom connector.
     *
     * EventId is carried in the SOCom message header.
     * No additional SOCom-specific event-ID mapping is required.
     *
     * @note Connector ownership depends on process role:
     *
     * gatewayd:
     * - kMwcomToDds: server connector
     * - kDdsToMwcom: client connector
     *
     * ddsd:
     * - kMwcomToDds: client connector
     * - kDdsToMwcom: server connector
     */
    struct ServiceResource final {
        /**
         * @brief Configured service identity.
         *
         * Contains:
         * - provider_id
         * - service_id
         * - instance_id
         *
         * Used when constructing outgoing SOCom message
         * headers and service availability notifications.
         *
         * The identity is configured during initialization
         * and remains unchanged during runtime.
         *
         * @note The provider id is gatewayd's local_provider_id
         *       for both directions (interim rule, 2026-10-12):
         *       today's ddsd builds its keys the same way, and
         *       both daemons must derive the same connector names.
         */
        SdKey key{};

        /**
         * @brief Logical direction of communication.
         *
         * Determines whether this process creates a
         * SOCom server or client connector.
         *
         * The direction is independent of connector
         * enable/disable state.
         */
        TransportDirection direction{};

        /**
         * @brief The service's configured events with their CDR bounds.
         *
         * Filled once during PrepareStorage(); a service has only
         * a few events, so a linear search is the fastest lookup.
         */
        std::vector<EventEntry> events;

        /**
         * @brief Maximum serialized CDR payload size in bytes.
         *
         * Calculated during PrepareStorage() using the
         * compiled datatype metadata from TypeRegistry.
         *
         * If a service contains multiple events, this
         * value is the maximum CDR bound across all events.
         *
         * Example:
         *
         *   Event A: 32 bytes
         *   Event B: 80 bytes
         *   Event C: 48 bytes
         *
         *   max_cdr_bytes = 80
         *
         * Returned by MaxPayloadBytes(ServiceIndex).
         *
         * @note Excludes the SOCom transport header.
         * @note Includes CDR representation overhead and
         *       padding as defined by the compiled type bound.
         */
        std::size_t max_cdr_bytes{0U};

        /**
         * @brief Physical payload slot capacity in bytes.
         *
         * Calculated during PrepareStorage() using checked
         * arithmetic and the required memory alignment.
         *
         * Must accommodate:
         * - SOCom message header
         * - Maximum serialized CDR payload
         * - Any required payload alignment
         *
         * Conceptually:
         *
         * slot_bytes = AlignUp(
         *     header_bytes + max_cdr_bytes,
         *     required_alignment);
         *
         * @note This represents the configured payload slot
         *       capacity, not necessarily all SOCom internal
         *       shared-memory allocation overhead.
         */
        std::size_t slot_bytes{0U};

        // New LoLa binding does not provide the old global IPC dispatch lock.
        std::mutex ingress_mutex;

        /**
         * @brief Number of preconfigured payload slots.
         *
         * The largest queue_depth of the service's events, kept within
         * [min_slots_per_service, max_slots_per_service]. queue_depth
         * already says how many samples the application wants buffered.
         *
         * Used to bound shared-memory consumption and
         * the number of simultaneously outstanding payloads.
         *
         * @note No additional slots are created by the
         *       gateway transport during runtime.
         */
        std::size_t slot_count{0U};

        /**
         * @brief Generation of the current service offer.
         *
         * Protected by data_mutex.
         *
         * Incremented on every logical availability transition.
         */
        std::uint32_t offer_generation{0U};
        // Outgoing logical state, protected by data_mutex.
        bool service_available{false};
        /**
         * @brief Latest logical availability requires publication.
         *
         * Set on Offer/StopOffer and on native subscription establishment.
         * If the peer is absent or native allocation/send fails, the worker
         * retries the latest state until acknowledged.
         * Atomic because the native subscription callback must not acquire
         * data_mutex (native callbacks may execute under binding locks).
         * This is a pending-send flag, not a peer acknowledgement.
         */
        std::atomic<bool> state_dirty{true};
        // Reverse channel callbacks never take data_mutex. Token identifies
        // the receiver's current synchronization attempt, not an offer.
        std::atomic<std::uint64_t> peer_token{0U};
        std::atomic<std::uint64_t> ack_token{0U};
        std::atomic<std::uint32_t> ack_generation{0U};
        std::atomic<bool> control_lost{false};
        std::atomic<std::uint64_t> receive_token{0U};
        std::atomic<std::uint64_t> accepted_token{0U};
        std::atomic<std::uint32_t> accepted_generation{0U};
        bool Acknowledged() const noexcept {
            const auto token = peer_token.load();
            return token != 0U && ack_token.load() == token &&
                   ack_generation.load() == offer_generation;
        }

        /**
         * @brief Number of automatic availability publication
         *        retries scheduled for the current request.
         *
         * Reset when a new availability publication is requested
         * or when publication succeeds.
         *
         * Atomic because publication requests can originate
         * from native subscription callbacks.
         */
        std::atomic<std::uint32_t> availability_retry_count{0U};
        // Protected by connection_monitor_mutex_. No runtime allocation.
        std::chrono::steady_clock::time_point retry_due{
            std::chrono::steady_clock::time_point::max()};
        std::uint64_t publication_revision{0U};

        // Incoming state, protected by ingress_mutex.
        bool remote_available{false};
        bool remote_state_known{false};
        std::uint32_t remote_generation{0U};

        /**
         * @brief Disabled SOCom server connector.
         *
         * Created during PrepareStorage() for resources
         * where the current process acts as a publisher.
         *
         * Owns the connector only before activation at Start().
         *
         * @note Only one of disabled_server and
         *       enabled_server may own the server connector
         *       at a given time.
         *
         * @note Remains empty for receiving resources.
         */
        score::socom::Disabled_server_connector::Uptr disabled_server;

        /**
         * @brief Enabled SOCom server connector.
         *
         * Owns the active publishing connector.
         *
         * The connector is selected directly using:
         *
         *   impl_->resources[service_index].enabled_server
         *
         * @note Must not be disabled or destroyed while
         *       an admitted send is using it.
         *
         * @note Remains empty for receiving resources.
         */
        score::socom::Enabled_server_connector::Uptr enabled_server;

        /**
         * @brief SOCom client connector for incoming data.
         *
         * Created during PrepareStorage() for resources
         * where the current process acts as a receiver.
         *
         * Used to:
         * - Establish the configured SOCom connection.
         * - Register receive callbacks.
         * - Receive serialized event messages.
         *
         * Each receive callback is associated with the
         * ServiceIndex assigned during initialization.
         *
         * The callback can therefore access the resource
         * directly without searching for SdKey.
         *
         * @note The client connector has its own lifecycle.
         *       It does not use the server's enabled/disabled
         *       ownership types.
         *
         * @note Remains empty for publishing resources.
         */
        score::socom::Client_connector::Uptr client;

        /** @brief Serializes logical availability, state publication and data sends. */
        std::mutex data_mutex;

        /**
         * @brief Whether the peer has subscribed to this service's event.
         *
         * Set only by the native subscription callback. Logical withdrawal
         * does not change this flag.
         */
        std::atomic<bool> peer_subscribed{false};  // Data event

        /**
         * @brief A series of refused sends is in progress (rate-limited logs).
         *
         * Only the first refusal of a series is logged; the first
         * success after it logs how many sends were refused.
         */
        std::atomic<bool> send_refused{false};
        std::atomic<std::uint64_t> refused_sends{0U};

        /**
         * @brief Received messages of this service that were dropped.
         *
         * Logged on the 1st, 2nd, 4th, 8th, ... drop, so that a faulty
         * peer cannot flood the log.
         */
        std::atomic<std::uint64_t> dropped_messages{0U};
    };

    /**
     * @brief Admission of one incoming callback (the callback door).
     *
     * Constructed at the start of every SOCom callback that calls into
     * the transport: it enters the door, or reports that the door is
     * closed and the callback must return at once. Its destructor leaves
     * the door on every return path, so StopIngressAndDrain() can wait
     * until no admitted callback is left.
     */
    class CallbackAdmission final {
       public:
        explicit CallbackAdmission(SocomTransport& transport) noexcept
            : transport_{transport},
              entered_{transport.TryEnterCallback()},
              previous_{t_callback_transport} {
            if (entered_) {
                t_callback_transport = &transport_;  // see RequireOutsideOwnCallback()
            }
        }

        ~CallbackAdmission() noexcept {
            if (entered_) {
                t_callback_transport = previous_;
                transport_.LeaveCallback();
            }
        }

        CallbackAdmission(const CallbackAdmission&) = delete;
        CallbackAdmission& operator=(const CallbackAdmission&) = delete;

        bool Entered() const noexcept { return entered_; }

       private:
        SocomTransport& transport_;
        const bool entered_;
        const SocomTransport* const previous_;
    };

    /**
     * @brief Admission of one outgoing operation (the send door).
     *
     * The same idea as CallbackAdmission, for SendAvailability() (and
     * the senders): ReleaseResources() closes the door and waits until
     * no admitted operation is left before it destroys the connectors.
     */
    class SendAdmission final {
       public:
        explicit SendAdmission(SocomTransport& transport) noexcept
            : transport_{transport}, entered_{transport.TryEnterSend()} {}

        ~SendAdmission() noexcept {
            if (entered_) {
                transport_.LeaveSend();
            }
        }

        SendAdmission(const SendAdmission&) = delete;
        SendAdmission& operator=(const SendAdmission&) = delete;

        bool Entered() const noexcept { return entered_; }

       private:
        SocomTransport& transport_;
        const bool entered_;
    };

    /**
     * @brief SOCom runtime owned by this transport instance.
     *
     * One runtime is shared by all data and control connectors
     * belonging to the current process.
     *
     * Created during PrepareStorage().
     *
     * @note Must outlive all SOCom connectors.
     *
     * @note Declared before connector-owning members so
     *       automatic member destruction occurs after them.
     */
    score::socom::Runtime::Uptr runtime;

    /**
     * @brief The IPC binding: gatewayd dials (client), ddsd listens (server).
     *
     * It bridges the two daemons' SOCom runtimes.
     */
    std::unique_ptr<gib::Gateway_ipc_binding_client> binding_client;
    std::unique_ptr<gib::Gateway_ipc_binding_server> binding_server;

    /**
     * @brief Dense registry of configured service resources.
     *
     * Populated during PrepareStorage() using ParsedConfig,
     * TypeRegistry and RuntimeCapacity.
     *
     * Each element is assigned a stable ServiceIndex equal
     * to its position in the vector.
     *
     * Example:
     *
     *   resources[0] -> Service A
     *   resources[1] -> Service B
     *   resources[2] -> Service C
     *
     * Runtime access:
     *
     *   auto& resource = impl_->resources[service_index];
     *
     * @note Created with its final size in one step, then filled
     *       in place (filled_resources counts the filled entries):
     *       the elements never move, so they may later hold members
     *       that cannot be moved, such as a mutex.
     * @note No insert, erase, resize or reordering is allowed
     *       after successful preparation.
     * @note Resources are cleared only after all active
     *       sends and callbacks have drained.
     */
    std::vector<ServiceResource> resources;

    /**
     * @brief Number of entries of resources that are filled.
     *
     * Equal to resources.size() after a successful PrepareStorage().
     */
    std::size_t filled_resources{0U};

    /**
     * @brief Total configured shared-memory budget in bytes.
     *
     * Calculated during PrepareStorage() using checked
     * arithmetic and validated capacity limits.
     *
     * Counts only application service regions:
     *
     * - The configured data pool of every published service.
     * - The minimal counterpart region of every received service.
     *
     * Native IPC connection monitoring does not require
     * additional shared-memory regions.
     *
     * Used to reject configurations exceeding
     * max_total_shm_bytes.
     *
     * @note Initialization metadata. Not modified for
     *       individual transmitted samples.
     */
    std::size_t total_shm_bytes{0U};
    socom::Disabled_server_connector::Uptr control_disabled;
    socom::Enabled_server_connector::Uptr control_server;
    socom::Client_connector::Uptr control_client;
    std::atomic<bool> shared_control_subscribed{false};
    std::atomic<bool> shared_control_received{false};
    // TODO(V10 multi-client): move these fields, control endpoints and owned
    // resource indices into a preallocated ClientContext per configured client.
    std::uint64_t local_session{0U};  // immutable after connector creation
    std::mutex heartbeat_mutex;
    std::uint64_t observed_session{0U};  // protected by heartbeat_mutex
    std::chrono::steady_clock::time_point last_heartbeat{};
    std::atomic<bool> peer_alive{false};

    std::optional<mw::GenericSkeleton> heartbeat_skeleton;
    std::optional<mw::GenericProxy> heartbeat_proxy;
    std::optional<mw::InstanceSpecifier> heartbeat_incoming;
    mw::GenericSkeletonEvent* heartbeat_tx{nullptr};
    mw::GenericProxyEvent* heartbeat_rx{nullptr};
    std::thread heartbeat_thread;
    std::atomic<bool> heartbeat_stop{true};
    std::uint64_t heartbeat_revision{0U};  // protected by heartbeat_mutex
    bool heartbeat_fresh{false};           // protected by heartbeat_mutex

    score::Result<void> PrepareHeartbeat(bool gateway) {
        auto registered = RegisterHeartbeatDeployment();

        if (!registered.has_value()) {
            return registered;
        }

        auto outgoing =
            mw::InstanceSpecifier::Create(std::string{kHeartbeatNames[gateway ? 0 : 1]});
        auto incoming =
            mw::InstanceSpecifier::Create(std::string{kHeartbeatNames[gateway ? 1 : 0]});

        if (!outgoing.has_value() || !incoming.has_value()) {
            return score::MakeUnexpected(DdsGwError::BadParameter);
        }

        heartbeat_incoming.emplace(std::move(incoming).value());

        const mw::EventInfo event{"Heartbeat", {sizeof(HeartbeatSample), alignof(HeartbeatSample)}};

        mw::GenericSkeletonServiceElementInfo info;
        info.events = score::cpp::span<const mw::EventInfo>{&event, 1U};
        auto skeleton = mw::GenericSkeleton::Create(outgoing.value(), info);

        if (!skeleton.has_value()) {
            return score::Unexpected{skeleton.error()};
        }

        heartbeat_skeleton.emplace(std::move(skeleton).value());
        const auto events = heartbeat_skeleton->GetEvents();
        const auto it = events.find("Heartbeat");

        if (it == events.cend()) {
            return score::MakeUnexpected(DdsGwError::EventNotFound);
        }

        heartbeat_tx = &const_cast<mw::GenericSkeletonEvent&>(it->second);

        return heartbeat_skeleton->OfferService();
    }

    // Only the heartbeat worker accesses the incoming proxy after startup.
    void TryBindHeartbeat() {
        if (heartbeat_rx || !heartbeat_incoming) {
            return;
        }
        auto handles = mw::GenericProxy::FindService(*heartbeat_incoming);
        if (!handles.has_value() || handles.value().size() != 1U) {
            return;
        }
        auto proxy = mw::GenericProxy::Create(*handles.value().begin());
        if (!proxy.has_value()) {
            return;
        }
        heartbeat_proxy.emplace(std::move(proxy).value());
        const auto events = heartbeat_proxy->GetEvents();
        const auto it = events.find("Heartbeat");
        if (it != events.cend()) {
            auto& event = const_cast<mw::GenericProxyEvent&>(it->second);
            if (event.Subscribe(1U).has_value()) {
                heartbeat_rx = &event;
                return;
            }
        }
        heartbeat_proxy.reset();
    }

    void RunHeartbeat(SocomTransport& owner) noexcept {
        std::uint64_t sequence{0U}, candidate_session{0U}, candidate_sequence{0U};
        bool baseline{false};
        auto deadline = std::chrono::steady_clock::now();
        while (!heartbeat_stop.load()) {
            TryBindHeartbeat();
            HeartbeatSample latest{};
            if (heartbeat_rx) {
                (void)heartbeat_rx->GetNewSamples(
                    [&latest](auto sample) {
                        if (sample) {
                            std::memcpy(&latest, sample.get(), sizeof(latest));
                        }
                    },
                    1U);
            }
            const auto now = std::chrono::steady_clock::now();
            bool changed{false};
            {
                const std::lock_guard<std::mutex> lock{heartbeat_mutex};
                if (heartbeat_fresh && now - last_heartbeat >= kPeerTimeout) {
                    heartbeat_fresh = false;
                    peer_alive.store(false);
                    ++heartbeat_revision;
                    baseline = false;
                    changed = true;
                }
                if (latest.session != 0U) {
                    if (!baseline || latest.session != candidate_session) {
                        if (heartbeat_fresh) {
                            heartbeat_fresh = false;
                            peer_alive.store(false);
                            ++heartbeat_revision;
                            changed = true;
                        }
                        candidate_session = latest.session;
                        candidate_sequence = latest.sequence;
                        baseline = true;
                    } else if (latest.sequence > candidate_sequence) {
                        candidate_sequence = latest.sequence;
                        last_heartbeat = now;
                        observed_session = latest.session;
                        if (!heartbeat_fresh) {
                            heartbeat_fresh = true;
                            ++heartbeat_revision;
                            changed = true;
                        }
                    }
                }
            }
            if (changed) {
                // Pair notification with the worker's wait mutex to avoid lost wakeups.
                const std::lock_guard<std::mutex> lock{owner.connection_monitor_mutex_};
                owner.connection_monitor_cv_.notify_one();
            }
            auto allocated = heartbeat_tx->Allocate();
            if (allocated.has_value()) {
                auto sample = std::move(allocated).value();
                const HeartbeatSample value{local_session, sequence + 1U};
                std::memcpy(sample.Get(), &value, sizeof(value));
                if (heartbeat_tx->Send(std::move(sample)).has_value()) {
                    ++sequence;
                }
            }
            deadline += kHeartbeatInterval;
            if (deadline <= std::chrono::steady_clock::now()) {
                deadline = std::chrono::steady_clock::now() + kHeartbeatInterval;
            }
            std::this_thread::sleep_until(deadline);
        }
    }

    void StopHeartbeat() noexcept {
        heartbeat_stop.store(true);
        peer_alive.store(false);
        if (heartbeat_thread.joinable()) {
            heartbeat_thread.join();
        }
    }

    void DestroyHeartbeat() noexcept {
        StopHeartbeat();
        heartbeat_rx = nullptr;
        heartbeat_proxy.reset();
        heartbeat_tx = nullptr;
        heartbeat_skeleton.reset();
        heartbeat_incoming.reset();
    }

    /**
     * @brief Set by Start(): from then on Set...Handler() is ignored.
     *
     * Protected by callback_mutex_.
     */
    bool handlers_frozen{false};

    /**
     * @brief Set when Start() failed after handing resources to the binding.
     *
     * A retry cannot work safely; the owner creates a new transport.
     * Protected by lifecycle_mutex_.
     */
    bool start_failed{false};

    const EventEntry* FindEvent(const ServiceResource& resource,
                                service::EventId event) const noexcept {
        for (const auto& entry : resource.events) {
            if (entry.id == event) {
                return &entry;
            }
        }
        return nullptr;
    }

    /**
     * @brief Refuses one send of `resource` and returns `error`.
     *
     * Runs on the sending hot path, so only the first refusal of a
     * series is logged. `expected` refusals (service not offered, peer
     * not subscribed yet) are normal moments of operation and logged
     * at Info; a SOCom or binding error (for example a full slot pool)
     * at Warn.
     */
    score::Unexpected RefuseSend(ServiceResource& resource, const score::result::Error& error,
                                 bool expected) noexcept {
        resource.refused_sends.fetch_add(1U, std::memory_order_relaxed);
        if (!resource.send_refused.exchange(true)) {
            if (expected) {
                score::mw::log::LogInfo()
                    << "[transport] "
                    << ", provider=" << resource.key.provider_id
                    << ", service=" << resource.key.service_id
                    << ", instance=" << resource.key.instance_id << ": sending is refused ("
                    << error.UserMessage() << "); refusals are counted until it works";
            } else {
                score::mw::log::LogWarn()
                    << "[transport] "
                    << ", provider=" << resource.key.provider_id
                    << ", service=" << resource.key.service_id
                    << ", instance=" << resource.key.instance_id << ": sending fails ("
                    << error.Message() << "); failures are counted until it works";
            }
        }
        return score::Unexpected{error};
    }

    /// Ends a series of refusals of `resource`: one relaxed load when there is none.
    void SendWorks(ServiceResource& resource) noexcept {
        if (resource.send_refused.load(std::memory_order_relaxed) &&
            resource.send_refused.exchange(false)) {
            score::mw::log::LogInfo()
                << "[transport] "
                << ", provider=" << resource.key.provider_id
                << ", service=" << resource.key.service_id
                << ", instance=" << resource.key.instance_id << ": sending works again, "
                << resource.refused_sends.exchange(0U) << " sends were refused";
        }
    }

    /**
     * @brief Why a received message must be dropped; empty if it is valid.
     *
     * A message arrives on the connector of one service. It is valid only
     * as a data message of that same service, for one of its configured
     * events, and within that event's CDR bound.
     */
    std::string_view DropReason(const ServiceResource& resource, const MessageHeader& header,
                                std::size_t cdr_bytes) const noexcept {
        if (header.kind != MessageHeader::Kind::kRouteData) {
            return "not a data message";
        }
        if ((header.provider_id != resource.key.provider_id) ||
            (header.service_id != resource.key.service_id) ||
            (header.instance_id != resource.key.instance_id)) {
            return "its header names another service";
        }
        const EventEntry* const entry = FindEvent(resource, header.event_id);
        if (entry == nullptr) {
            return "its event is not configured for this service";
        }
        if (cdr_bytes > entry->max_cdr_bytes) {
            return "its CDR is larger than the event's bound";
        }
        return {};
    }

    void CountDrop(ServiceResource& resource, std::string_view reason) noexcept {
        const std::uint64_t drops =
            resource.dropped_messages.fetch_add(1U, std::memory_order_relaxed) + 1U;

        // Log only the first and power-of-two occurrences.
        // This limits logging during repeated malformed
        // or incorrectly routed messages.
        if ((drops & (drops - 1U)) == 0U) {
            score::mw::log::LogWarn() << "[transport] dropped message"
                                      << ", provider=" << resource.key.provider_id
                                      << ", service=" << resource.key.service_id
                                      << ", instance=" << resource.key.instance_id
                                      << ", reason=" << reason << ", total_drops=" << drops;
        }
    }

    /** Publish a complete logical state snapshot under data_mutex.
     * Failed sends leave the snapshot dirty for the worker to retry.
     */
    enum class PublicationResult { kDone, kSubmissionFailed, kAwaitingReply };

    PublicationResult PublishState(ServiceResource& resource) noexcept {
        if (!control_server || !shared_control_subscribed.load() ||
            resource.peer_token.load() == 0U) {
            return PublicationResult::kSubmissionFailed;
        }
        // Claim the pending notification before calling native code. A
        // concurrent subscription callback can set it again without losing
        // its replay request. Restore the flag on every failed submission.
        if (!resource.state_dirty.exchange(false) && resource.Acknowledged()) {
            return PublicationResult::kDone;
        }

        score::mw::log::LogInfo() << "[DBG-SD-TX-ATTEMPT]"
                                  << ", service=" << resource.key.service_id
                                  << ", instance=" << resource.key.instance_id
                                  << ", available=" << resource.service_available
                                  << ", generation=" << resource.offer_generation
                                  << ", data_subscribed=" << resource.peer_subscribed.load()
                                  << ", sd_subscribed=" << shared_control_subscribed.load();

        auto payload = control_server->allocate_event_payload(0U);
        if (!payload.has_value()) {
            resource.state_dirty.store(true);
            return PublicationResult::kSubmissionFailed;
        }
        auto& sample = payload.value();
        const MessageHeader header{MessageHeader::Kind::kServiceState,
                                   resource.key.provider_id,
                                   resource.key.service_id,
                                   resource.key.instance_id,
                                   static_cast<std::uint16_t>(resource.service_available ? 1U : 0U),
                                   0U,
                                   resource.offer_generation};
        if (sample.wdata().size() < kSnapshotBytes) {
            resource.state_dirty.store(true);
            return PublicationResult::kSubmissionFailed;
        }
        const AvailabilityControl message{header, resource.peer_token.load(), 2U, 0U};
        std::memcpy(sample.wdata().data(), &message, sizeof(message));
        if (!sample.shrink(kSnapshotBytes)) {
            resource.state_dirty.store(true);
            return PublicationResult::kSubmissionFailed;
        }
        const auto sent = control_server->update_event(0U, std::move(sample));
        if (!sent.has_value()) {
            resource.state_dirty.store(true);
            return PublicationResult::kSubmissionFailed;
        }
        // Native submission is not acceptance: the worker retries until ACK.
        score::mw::log::LogInfo() << "[transport] availability submitted, service="
                                  << resource.key.service_id
                                  << ", instance=" << resource.key.instance_id
                                  << ", available=" << resource.service_available
                                  << ", generation=" << resource.offer_generation;
        return resource.Acknowledged() ? PublicationResult::kDone
                                       : PublicationResult::kAwaitingReply;
    }

    PublicationResult PublishControl(ServiceResource& resource) noexcept {
        if (!control_server || !shared_control_subscribed.load()) {
            return PublicationResult::kDone;  // subscription callback will replay
        }
        const auto token = resource.receive_token.load();
        if (token == 0U) {
            return PublicationResult::kDone;
        }
        const bool accepted = resource.accepted_token.load() == token;
        const MessageHeader header{MessageHeader::Kind::kServiceState,
                                   resource.key.provider_id,
                                   resource.key.service_id,
                                   resource.key.instance_id,
                                   0U,
                                   0U,
                                   resource.accepted_generation.load()};
        const AvailabilityControl message{header, token, accepted ? 1U : 0U, 0U};
        auto payload = control_server->allocate_event_payload(0U);
        if (!payload.has_value()) {
            return PublicationResult::kSubmissionFailed;
        }
        auto& sample = payload.value();
        if (sample.wdata().size() < sizeof(message)) {
            return PublicationResult::kSubmissionFailed;
        }
        std::memcpy(sample.wdata().data(), &message, sizeof(message));
        if (!sample.shrink(sizeof(message))) {
            return PublicationResult::kSubmissionFailed;
        }
        const auto sent = control_server->update_event(0U, std::move(sample));
        // Retry requests until a matching snapshot arrives. ACK loss is
        // recovered by the sender retransmitting its snapshot.
        return !sent.has_value()
                   ? PublicationResult::kSubmissionFailed
                   : (accepted ? PublicationResult::kDone : PublicationResult::kAwaitingReply);
    }

    /** Build identical IPC identities from the same ordered gateway configuration.
     * IDs 0xC000..0xC3FF are reserved for this adapter deployment.
     */
    /** TODO: Introduce collision-free SOCom service ID allocation.
     *
     * Internal SOCom service IDs are currently generated from
     * hardcoded ranges. These IDs may conflict with other
     * mw::com services configured on the same ECU.
     *
     * Future implementation:
     * - Reserve an ECU-wide internal SOCom service ID range.
     * - Remove hardcoded application and control service IDs.
     * - Generate deterministic service ID mappings at configuration time.
     * - Validate uniqueness, range capacity and known ID collisions.
     * - Preserve stable mappings across configuration changes.
     * - Verify identical mappings between Gatewayd and DDSD.
     * - Support independent mappings for multiple DDSD clients.
     * - Reject initialization on invalid or conflicting mappings.
     *
     * Perform all allocation and validation during initialization.
     */
    ipc::Service_configs BuildBindingServices(TransportRole role) const {
        ipc::Service_configs services;
        services.reserve(resources.size() + 2U);
        for (std::size_t index = 0; index < resources.size(); ++index) {
            const auto& resource = resources[index];
            services.push_back(ipc::Service_config{
                DirectionInterface(resource.direction),
                socom::Service_instance{InstanceName(resource.key)},
                "bridged_dds_" + InstanceName(resource.key),
                static_cast<std::uint16_t>(0xC000U + index),
                1U,
                IsPublisher(role, resource.direction) ? ipc::Role::provider : ipc::Role::consumer,
                {{"Data", ipc::Mw_com_event_id{1U}, resource.slot_bytes}},
                resource.slot_count});
        }
        for (unsigned direction = 0U; direction < 2U; ++direction) {
            const bool gateway_sender = direction == 0U;
            const std::string name =
                gateway_sender ? "bridged_dds_gw_control_g2d" : "bridged_dds_gw_control_d2g";
            services.push_back(ipc::Service_config{
                ControlInterface(),
                socom::Service_instance{name},
                name,
                static_cast<std::uint16_t>(0xC400U + direction),
                1U,
                (gateway_sender == (role == TransportRole::kGatewayd)) ? ipc::Role::provider
                                                                       : ipc::Role::consumer,
                {{"Control", ipc::Mw_com_event_id{1U}, sizeof(AvailabilityControl)}},
                20U});
        }
        return services;
    }

    std::vector<std::byte> BuildBindingManifest() const {
        std::string text{"DDSGW6;"};
        for (const auto& resource : resources) {
            text += InstanceName(resource.key) + ":" +
                    std::to_string(static_cast<unsigned>(resource.direction)) + ":" +
                    std::to_string(resource.slot_bytes) + ":" +
                    std::to_string(resource.slot_count) + ";";
        }
        const auto* bytes = reinterpret_cast<const std::byte*>(text.data());
        return {bytes, bytes + text.size()};
    }

    /**
     * @brief Destroys the SOCom objects, newest first.
     *
     * Connectors -> binding -> message passing -> shared memory -> runtime.
     * A connector's destructor waits until its running callbacks have
     * returned, so once the connectors are gone, nothing calls into the
     * transport any more. Destroying the services before the control
     * link lets the peer see each service go before the link.
     *
     * Safe after a partial preparation: empty pointers are skipped.
     */
    void DestroySocomObjects() noexcept {
        for (auto& resource : resources) {
            resource.client.reset();
            resource.enabled_server.reset();
            resource.disabled_server.reset();
        }

        control_client.reset();
        control_server.reset();
        control_disabled.reset();
        shared_control_subscribed.store(false);
        shared_control_received.store(false);
        binding_client.reset();
        binding_server.reset();

        runtime.reset();
    }
};

// -----------------------------------------------------------------------------------------------
// Construction
// -----------------------------------------------------------------------------------------------

SocomTransport::SocomTransport(TransportRole role, TransportConfig config)
    : role_(role), config_(std::move(config)), impl_(std::make_unique<Impl>()) {}

SocomTransport::~SocomTransport() noexcept {
    // The handlers and mutexes are destroyed BEFORE impl_ (they are declared after it), while the
    // binding's threads can still run callbacks. So callbacks are stopped and the SOCom objects
    // destroyed here, while everything they use still exists.
    RequireOutsideOwnCallback(*this, "~SocomTransport()");
    StopAndDrain();
}

score::Result<std::unique_ptr<SocomTransport>> SocomTransport::Create(
    TransportRole role, const TransportConfig& config) {
    std::unique_ptr<SocomTransport> transport{new SocomTransport(role, config)};

    const auto valid = transport->ValidateConfiguration();
    if (!valid.has_value()) {
        return score::Unexpected{valid.error()};
    }
    return score::Result<std::unique_ptr<SocomTransport>>{std::move(transport)};
}

score::Result<void> SocomTransport::ValidateConfiguration() const {
    if (config_.channel_name.empty()) {
        return Reject(DdsGwError::BadParameter, "channel_name is empty");
    }
    if (config_.min_slots_per_service == 0U) {
        return Reject(DdsGwError::BadParameter, "min_slots_per_service must be at least 1");
    }
    if (config_.min_slots_per_service > config_.max_slots_per_service) {
        return Reject(DdsGwError::BadParameter,
                      "min_slots_per_service is larger than max_slots_per_service");
    }
    return {};
}

score::Result<void> SocomTransport::StartConnectionMonitor() {
    // Both roles publish logical availability snapshots. Only Gatewayd
    // observes the native control connection through binding_client.
    if (role_ == TransportRole::kGatewayd && impl_->binding_client == nullptr) {
        return Reject(DdsGwError::NotInitialized, "IPC binding client is not available");
    }

    if (connection_monitor_thread_.joinable()) {
        return Reject(DdsGwError::AlreadyInitialized, "Connection monitor already started");
    }

    connection_monitor_stop_.store(false, std::memory_order_release);

    try {
        connection_monitor_thread_ = std::thread{[this]() { ConnectionMonitorLoop(); }};
    } catch (const std::system_error&) {
        connection_monitor_stop_.store(true, std::memory_order_release);

        return Reject(DdsGwError::Error, "Failed to create connection monitor thread");
    }

    return {};
}

// TODO: Replace this periodic connection-monitoring loop
// with event-driven connection notifications once the native
// SOCom IPC binding provides a connection lifecycle callback.
//
// Preserve the existing callback admission, shutdown draining,
// duplicate notification suppression and disconnected service
// availability registration mechanisms.
//
// Native connection callbacks shall not directly invoke
// application link handlers or perform service management
// operations from the SOCom callback context.
void SocomTransport::RequestAvailabilityPublication(ServiceIndex index, bool is_retry) noexcept {
    {
        const std::lock_guard<std::mutex> lock{connection_monitor_mutex_};
        // Both forward and reverse control resources can request work. The resource
        // table is immutable while callbacks and the worker are active.
        if (index >= impl_->resources.size()) {
            return;
        }

        auto& resource = impl_->resources[index];
        if (!is_retry) {
            resource.availability_retry_count.store(0U);
            ++resource.publication_revision;
            resource.retry_due = std::chrono::steady_clock::time_point::max();
        }

        // A queued index refers to the latest state in the resource, not a
        // historical transition. Updating that state needs no new queue slot.
        // Search only occupied queue entries, and only on a publication request.
        auto position = pending_head_;
        for (std::size_t count = 0U; count < pending_count_; ++count) {
            if (pending_services_[position] == index) {
                return;
            }
            position = (position + 1U) % pending_services_.size();
        }

        // One pending entry per service; the worker holds its popped index
        // separately. A full queue already contains every configured service index.
        if (pending_count_ >= pending_services_.size()) {
            // Defensive guard: unreachable with a valid immutable registry.
            return;
        }
        pending_services_[pending_tail_] = index;
        pending_tail_ = (pending_tail_ + 1U) % pending_services_.size();
        ++pending_count_;
    }
    connection_monitor_cv_.notify_one();
}

void SocomTransport::ConnectionMonitorLoop() noexcept {
    // Both roles derive peer lifecycle from the native polling heartbeat.
    std::uint64_t active_revision{0U};
    std::uint64_t active_session{0U};
    bool active{false};
    while (!connection_monitor_stop_.load(std::memory_order_acquire)) {
        // Process liveness before service work, including under queue load.
        const auto now = std::chrono::steady_clock::now();

        {
            const Impl::SendAdmission admission{*this};
            if (!admission.Entered()) {
                return;
            }
            std::uint64_t session{};
            bool fresh{};
            std::uint64_t revision{};
            {
                const std::lock_guard<std::mutex> lock{impl_->heartbeat_mutex};
                session = impl_->observed_session;
                fresh = impl_->heartbeat_fresh && now - impl_->last_heartbeat < kPeerTimeout;
                revision = impl_->heartbeat_revision;
            }
            if (active && (!fresh || session != active_session || revision != active_revision ||
                           !impl_->peer_alive.load())) {
                impl_->peer_alive.store(false);
                active = false;
                score::mw::log::LogWarn() << "[transport] heartbeat peer lost or replaced";
                for (std::size_t i = 0U; i < impl_->resources.size(); ++i) {
                    auto& resource = impl_->resources[i];
                    if (IsPublisher(role_, resource.direction)) {
                        const std::lock_guard<std::mutex> lock{resource.data_mutex};
                        resource.peer_token.store(0U);
                        resource.ack_token.store(0U);
                        resource.state_dirty.store(true);
                    } else {
                        const std::lock_guard<std::mutex> lock{resource.ingress_mutex};
                        resource.accepted_token.store(0U);
                        resource.receive_token.fetch_add(1U);
                        const bool was_available = resource.remote_available;
                        resource.remote_available = false;
                        resource.remote_state_known = false;
                        if (was_available) {
                            OnAvailabilityIpc(resource.key, false);
                        }
                    }
                    RequestAvailabilityPublication(static_cast<ServiceIndex>(i));
                }
                if (role_ == TransportRole::kGatewayd) {
                    OnDdsdDisconnected();
                }
            }
            if (!active && fresh) {
                // Do not reopen if another incarnation arrived during cleanup.
                {
                    const std::lock_guard<std::mutex> lock{impl_->heartbeat_mutex};
                    if (impl_->heartbeat_fresh && impl_->heartbeat_revision == revision &&
                        impl_->observed_session == session &&
                        std::chrono::steady_clock::now() - impl_->last_heartbeat < kPeerTimeout) {
                        active_session = session;
                        active_revision = revision;
                        active = true;
                        impl_->peer_alive.store(true);
                    }
                }
                if (active) {
                    score::mw::log::LogInfo() << "[transport] heartbeat peer established";
                    if (role_ == TransportRole::kGatewayd) {
                        OnDdsdConnected();
                    }
                    for (std::size_t i = 0U; i < impl_->resources.size(); ++i) {
                        RequestAvailabilityPublication(static_cast<ServiceIndex>(i));
                    }
                }
            }
        }

        ServiceIndex index{};
        std::uint64_t revision{};
        {
            std::unique_lock<std::mutex> lock{connection_monitor_mutex_};
            // Immediate state changes always precede expired retry timers.
            if (pending_count_ != 0U) {
                index = pending_services_[pending_head_];
                pending_head_ = (pending_head_ + 1U) % pending_services_.size();
                --pending_count_;
            } else {
                auto deadline = std::chrono::steady_clock::time_point::max();
                bool found{false};
                for (std::size_t i = 0U; i < impl_->resources.size(); ++i) {
                    const auto due = impl_->resources[i].retry_due;
                    if (due < deadline) {
                        deadline = due;
                        index = static_cast<ServiceIndex>(i);
                        found = true;
                    }
                }
                if (!found || deadline > std::chrono::steady_clock::now()) {
                    const auto supervision_deadline =
                        std::chrono::steady_clock::now() + kHeartbeatInterval;
                    deadline = std::min(deadline, supervision_deadline);
                    if (!connection_monitor_stop_.load(std::memory_order_acquire)) {
                        if (deadline == std::chrono::steady_clock::time_point::max()) {
                            connection_monitor_cv_.wait(lock);
                        } else {
                            connection_monitor_cv_.wait_until(lock, deadline);
                        }
                    }
                    continue;
                }
            }
            auto& resource = impl_->resources[index];
            resource.retry_due = std::chrono::steady_clock::time_point::max();
            revision = resource.publication_revision;
        }

        auto result = Impl::PublicationResult::kDone;
        {
            const Impl::SendAdmission admission{*this};
            if (!admission.Entered()) {
                return;
            }
            auto& resource = impl_->resources[index];
            if (!IsPublisher(role_, resource.direction) && resource.control_lost.exchange(false)) {
                const std::lock_guard<std::mutex> ingress_lock{resource.ingress_mutex};
                if (resource.remote_available &&
                    resource.accepted_token.load() != resource.receive_token.load()) {
                    resource.remote_available = false;
                    resource.remote_state_known = false;
                    OnAvailabilityIpc(resource.key, false);
                }
            }
            const std::lock_guard<std::mutex> lock{resource.data_mutex};
            // No retry while disconnected. A new subscription queues replay.
            if (!impl_->peer_alive.load()) {
                // Keep actual local state; replay on heartbeat establishment.
                result = Impl::PublicationResult::kDone;
            } else if (!IsPublisher(role_, resource.direction)) {
                result = impl_->PublishControl(resource);
            } else if ((resource.state_dirty.load() || !resource.Acknowledged()) &&
                       impl_->control_server && impl_->shared_control_subscribed.load() &&
                       resource.peer_token.load() != 0U) {
                result = impl_->PublishState(resource);
            }
        }

        // A newer immediate request supersedes this attempt and its timer.
        const std::lock_guard<std::mutex> queue_lock{connection_monitor_mutex_};
        auto& resource = impl_->resources[index];
        if (revision != resource.publication_revision) {
            continue;
        }
        if (result == Impl::PublicationResult::kDone) {
            resource.availability_retry_count.store(0U);
        } else if (resource.availability_retry_count.load() < kMaxAvailabilityRetries) {
            resource.availability_retry_count.fetch_add(1U);
            const auto delay = result == Impl::PublicationResult::kSubmissionFailed
                                   ? kAvailabilityRetryDelay
                                   : std::chrono::milliseconds{100};
            resource.retry_due = std::chrono::steady_clock::now() + delay;
        } else {
            score::mw::log::LogError() << "[transport] Availability retries exhausted"
                                       << ", service=" << resource.key.service_id
                                       << ", instance=" << resource.key.instance_id;
        }
    }
}

void SocomTransport::StopConnectionMonitor() noexcept {
    {
        const std::lock_guard<std::mutex> lock{connection_monitor_mutex_};

        connection_monitor_stop_.store(true, std::memory_order_release);
    }

    connection_monitor_cv_.notify_all();

    if (connection_monitor_thread_.joinable()) {
        connection_monitor_thread_.join();
    }
}

// -----------------------------------------------------------------------------------------------
// PrepareStorage(): build the resource table once.
// -----------------------------------------------------------------------------------------------

score::Result<void> SocomTransport::PrepareStorage(const config::ParsedConfig& config,
                                                   const dds::TypeRegistry& types,
                                                   const runtime::RuntimeCapacity& capacity) {
    const std::lock_guard<std::mutex> lock{lifecycle_mutex_};

    if (resources_released_.load() || stopping_.load()) {
        return Reject(DdsGwError::PreconditionNotMet, "PrepareStorage() after shutdown");
    }
    if (prepared_.load()) {
        return Reject(DdsGwError::AlreadyInitialized, "PrepareStorage() called twice");
    }

    // No connector is ever created after PrepareStorage(), so the capacity that the rest of the
    // gateway was sized with must describe exactly these services.
    if ((capacity.local_services != config.local_services.size()) ||
        (capacity.remote_services != config.remote_services.size())) {
        score::mw::log::LogError()
            << "[transport] capacity has " << capacity.local_services << " local and "
            << capacity.remote_services << " remote services, the configuration "
            << config.local_services.size() << " and " << config.remote_services.size();
        return Reject(DdsGwError::ConfigurationMismatch,
                      "the runtime capacity does not match the configuration");
    }

    const std::size_t service_count = config.local_services.size() + config.remote_services.size();

    if (service_count > 512U) {
        score::mw::log::LogError()
            << "[transport] " << service_count << " services, the binding supports at most " << 512U
            << " service entries";

        return Reject(DdsGwError::OutOfResources,
                      "too many services: the binding's Connect message "
                      "cannot carry all service entries");
    }

    // Native AddServiceConfiguration carries at most 1024 consumer event sizes.
    // Each Gatewayd consumer data service contributes one entry, plus shared control.
    if (config.remote_services.size() + 1U > 1024U) {
        return Reject(DdsGwError::OutOfResources,
                      "too many consumer events for forward and reverse IPC configuration");
    }

    // The table gets its final size once and is filled in place (see Impl::resources).
    impl_->resources = std::vector<Impl::ServiceResource>(service_count);
    // Allocate the entire notification queue before creating native callbacks.
    pending_services_.resize(service_count);
    pending_head_ = pending_tail_ = pending_count_ = 0U;
    impl_->filled_resources = 0U;

    // The shared-memory budget contains only configured
    // application service regions.
    //
    // PrepareServiceResource() adds each publisher pool
    // or consumer counterpart region using checked arithmetic.
    impl_->total_shm_bytes =
        ipc::kNumber_of_sample_slots * (sizeof(AvailabilityControl) + ipc::kSample_prefix_size) +
        4U * sizeof(HeartbeatSample);
    if (config_.max_total_shm_bytes != 0U && impl_->total_shm_bytes > config_.max_total_shm_bytes) {
        RollbackStartup();
        return Reject(DdsGwError::OutOfResources, "control pool exceeds shared memory budget");
    }
    // Interim rule: gatewayd's provider id for both directions (see ServiceResource::key).
    for (const auto& group : config.local_services) {
        const auto prepared = PrepareServiceResource(group, TransportDirection::kMwcomToDds,
                                                     config.local_provider_id, types, capacity);
        if (!prepared.has_value()) {
            RollbackStartup();
            return prepared;
        }
    }
    for (const auto& group : config.remote_services) {
        const auto prepared = PrepareServiceResource(group, TransportDirection::kDdsToMwcom,
                                                     config.local_provider_id, types, capacity);
        if (!prepared.has_value()) {
            RollbackStartup();
            return prepared;
        }
    }

    // Every SOCom object is created now, from the table; Start() only activates them.
    auto created = CreateRuntime();

    if (created.has_value()) {
        created = CreateBinding();
    }

    if (created.has_value()) {
        created = CreateDataConnectors();
    }
    if (created.has_value()) {
        created = impl_->PrepareHeartbeat(role_ == TransportRole::kGatewayd);
    }

    if (!created.has_value()) {
        RollbackStartup();
        return created;
    }

    // All resource tables and SOCom connectors
    // have been successfully prepared.
    //
    // Availability registration is permitted from
    // this point, including before Start().
    {
        const std::lock_guard<std::mutex> send_lock{send_mutex_};

        prepared_.store(true);

        accepting_sends_ = true;
    }

    score::mw::log::LogInfo() << "[transport] " << RoleName(role_) << " prepared " << service_count
                              << " services, " << impl_->total_shm_bytes
                              << " bytes of own shared memory";
    for (std::size_t index = 0U; index < impl_->resources.size(); ++index) {
        const auto& resource = impl_->resources[index];
        score::mw::log::LogInfo() << "[transport]   [" << index << "] " << resource.key.provider_id
                                  << "_" << resource.key.service_id << "_"
                                  << resource.key.instance_id << " "
                                  << DirectionName(resource.direction) << ": "
                                  << resource.events.size() << " events, max CDR "
                                  << resource.max_cdr_bytes << " B, " << resource.slot_count
                                  << " x " << resource.slot_bytes << " B slots";
    }
    return {};
}

score::Result<void> SocomTransport::PrepareServiceResource(
    const config::ServiceGroup& group, TransportDirection direction,
    service::ProviderId provider_id, const dds::TypeRegistry& types,
    const runtime::RuntimeCapacity& /*capacity*/) {
    if (impl_->filled_resources >= impl_->resources.size()) {
        return Reject(DdsGwError::Error, "more services than resource table entries");
    }

    const SdKey key{provider_id, group.key.service_id, group.key.instance_id};

    // One key, one connector name, one pair of shared-memory names: a key may appear only once,
    // in either direction.
    for (std::size_t index = 0U; index < impl_->filled_resources; ++index) {
        if (impl_->resources[index].key == key) {
            score::mw::log::LogError()
                << "[transport] service " << key.provider_id << "_" << key.service_id << "_"
                << key.instance_id << " is configured twice";
            return Reject(DdsGwError::DuplicateServiceConfiguration,
                          "a service is configured more than once");
        }
    }
    if (group.events.empty()) {
        return Reject(DdsGwError::BadParameter, "a service without events cannot carry data");
    }

    auto& resource = impl_->resources[impl_->filled_resources];
    resource.events.clear();
    resource.events.reserve(group.events.size());

    std::size_t max_cdr_bytes{0U};
    std::uint32_t max_queue_depth{0U};
    for (const auto& event : group.events) {
        if (impl_->FindEvent(resource, event.event_id) != nullptr) {
            return Reject(DdsGwError::DuplicateEventId,
                          "an event id is configured twice in one service");
        }

        const dds::IDataType* const type = types.Find(event.data_type_id);
        if (type == nullptr) {
            score::mw::log::LogError()
                << "[transport] datatype '" << event.data_type_id << "' of event " << event.event_id
                << " is not in the type registry";
            return Reject(DdsGwError::DynamicTypeNotFound,
                          "an event's datatype is not in the type registry");
        }

        const auto& bounds = type->SizeBounds();
        const bool supported = (type->DefaultRepresentation() == dds::DataRepresentation::kXcdr1)
                                   ? bounds.supports_xcdr1
                                   : bounds.supports_xcdr2;
        const std::size_t event_max_cdr_bytes = type->DefaultSerializedSize();
        if (!supported || (event_max_cdr_bytes == 0U)) {
            return Reject(DdsGwError::BadParameter,
                          "an event's datatype has no CDR bound for its default representation");
        }

        resource.events.push_back(Impl::EventEntry{event.event_id, event_max_cdr_bytes});
        max_cdr_bytes = std::max(max_cdr_bytes, event_max_cdr_bytes);
        max_queue_depth = std::max(max_queue_depth, event.queue_depth);
    }

    std::size_t message_bytes{0U};
    if (!CheckedAdd(kMessageHeaderBytes, max_cdr_bytes, message_bytes) ||
        (message_bytes > config_.max_ipc_message_bytes)) {
        score::mw::log::LogError()
            << "[transport] service " << key.service_id << "_" << key.instance_id << " needs "
            << kMessageHeaderBytes << " + " << max_cdr_bytes
            << " bytes per message, max_ipc_message_bytes is " << config_.max_ipc_message_bytes;
        return Reject(DdsGwError::BadParameter,
                      "the largest event of a service exceeds max_ipc_message_bytes");
    }

    std::size_t slot_bytes{0U};
    if (!AlignUp(message_bytes, kSlotAlignment, slot_bytes)) {
        return Reject(DdsGwError::OutOfResources, "slot size overflows");
    }
    // The new binding fixes the provider pool at 20 LoLa samples.
    // The consumer's subscription count must not exceed that pool.
    const std::size_t slot_count = std::clamp<std::size_t>(
        max_queue_depth, config_.min_slots_per_service, config_.max_slots_per_service);
    if (slot_count > ipc::kNumber_of_sample_slots ||
        slot_bytes > std::numeric_limits<std::uint32_t>::max()) {
        return Reject(DdsGwError::BadParameter, "new SOCom slot or payload limit exceeded");
    }
    std::size_t own_region_bytes{0U};
    std::size_t sample_bytes{0U};
    if (!CheckedAdd(slot_bytes, ipc::kSample_prefix_size, sample_bytes) ||
        !CheckedMultiply(IsPublisher(role_, direction) ? sample_bytes : 0U,
                         ipc::kNumber_of_sample_slots, own_region_bytes)) {
        return Reject(DdsGwError::OutOfResources, "LoLa sample budget overflows");
    }
    std::size_t total_shm_bytes{0U};
    if (!CheckedAdd(impl_->total_shm_bytes, own_region_bytes, total_shm_bytes) ||
        ((config_.max_total_shm_bytes != 0U) && (total_shm_bytes > config_.max_total_shm_bytes))) {
        score::mw::log::LogError()
            << "[transport] shared memory would reach " << total_shm_bytes
            << " bytes, max_total_shm_bytes is " << config_.max_total_shm_bytes;
        return Reject(DdsGwError::OutOfResources, "the services exceed max_total_shm_bytes");
    }

    resource.key = key;
    resource.direction = direction;
    resource.max_cdr_bytes = max_cdr_bytes;
    resource.slot_bytes = slot_bytes;
    resource.slot_count = slot_count;
    impl_->total_shm_bytes = total_shm_bytes;
    ++impl_->filled_resources;
    return {};
}

score::Result<void> SocomTransport::CreateRuntime() {
    // Ours only: it never touches the peer's runtime. The binding connects the two.
    impl_->runtime = socom::create_runtime();
    if (impl_->runtime == nullptr) {
        return Reject(DdsGwError::Error, "creating the SOCom runtime failed");
    }
    return {};
}

score::Result<void> SocomTransport::CreateBinding() {
    if (role_ != TransportRole::kDdsd) {
        return {};
    }

    // DDSD already has its configured application routes. Accept only the
    // exact route manifest sent by the configured Gatewayd peer.
    impl_->binding_server = ipc::create_server(
        *impl_->runtime, config_.channel_name,
        [this](score::cpp::span<std::byte const> manifest,
               const ipc::Add_bridged_services& add_services) {
            const auto expected = impl_->BuildBindingManifest();
            if (manifest.size() != expected.size() ||
                !std::equal(manifest.begin(), manifest.end(), expected.begin())) {
                return false;
            }
            return add_services(impl_->BuildBindingServices(role_));
        });
    if (!impl_->binding_server) {
        return Reject(DdsGwError::Error, "creating mw::com IPC server failed");
    }
    return {};
}

score::Result<void> SocomTransport::CreateDataConnectors() {
    const bool gateway = role_ == TransportRole::kGatewayd;
    const socom::Service_instance outgoing{
        std::string{gateway ? "bridged_dds_gw_control_g2d" : "bridged_dds_gw_control_d2g"}};
    const socom::Service_instance incoming{
        std::string{gateway ? "bridged_dds_gw_control_d2g" : "bridged_dds_gw_control_g2d"}};
    // Initialize synchronization tokens before registering native callbacks.
    std::random_device random;
    impl_->local_session = (static_cast<std::uint64_t>(random()) << 32U) | random();
    if (impl_->local_session == 0U) {
        impl_->local_session = 1U;
    }
    for (auto& resource : impl_->resources) {
        if (!IsPublisher(role_, resource.direction)) {
            const auto token = (static_cast<std::uint64_t>(random()) << 32U) | random();
            resource.receive_token.store(token == 0U ? 1U : token);
        }
    }
    auto control_tx = EventServerCallbacks();
    control_tx.on_event_subscription_change = [this](socom::Enabled_server_connector&,
                                                     socom::Event_id event,
                                                     socom::Event_state state) noexcept {
        if (event != 0U) {
            return;
        }
        const bool subscribed = state == socom::Event_state::subscribed;
        const bool previous = impl_->shared_control_subscribed.exchange(subscribed);
        if (previous == subscribed) {
            return;
        }
        for (std::size_t index = 0U; index < impl_->resources.size(); ++index) {
            auto& item = impl_->resources[index];
            if (!subscribed || !previous) {
                item.ack_token.store(0U);
                item.state_dirty.store(true);
                if (IsPublisher(role_, item.direction)) {
                    item.peer_token.store(0U);
                }
                if (!IsPublisher(role_, item.direction)) {
                    item.control_lost.store(true);
                    item.accepted_token.store(0U);
                    item.receive_token.fetch_add(1U);
                }
            }
            RequestAvailabilityPublication(static_cast<ServiceIndex>(index));
        }
    };
    auto tx = impl_->runtime->make_server_connector(
        socom::Server_service_interface_definition{ControlInterface(), socom::to_num_of_methods(0U),
                                                   socom::to_num_of_events(1U)},
        outgoing, std::move(control_tx));
    if (!tx.has_value()) {
        return score::Unexpected{tx.error()};
    }
    impl_->control_disabled = std::move(tx).value();
    auto control_rx = IgnoringClientCallbacks();
    control_rx.on_service_state_change =
        [this](const socom::Client_connector& connector, socom::Service_state state,
               const socom::Server_service_interface_definition&) noexcept {
            const Impl::CallbackAdmission admission{*this};
            if (!admission.Entered()) {
                return;
            }
            impl_->shared_control_received.store(false);
            for (std::size_t index = 0U; index < impl_->resources.size(); ++index) {
                auto& item = impl_->resources[index];
                item.ack_token.store(0U);
                item.state_dirty.store(true);
                if (IsPublisher(role_, item.direction)) {
                    item.peer_token.store(0U);
                } else {
                    item.control_lost.store(true);
                    item.accepted_token.store(0U);
                    item.receive_token.fetch_add(1U);
                }
                RequestAvailabilityPublication(static_cast<ServiceIndex>(index));
            }
            if (state == socom::Service_state::available) {
                const auto result = connector.subscribe_event(0U, socom::Event_mode::update);
                if (!result.has_value()) {
                    score::mw::log::LogError() << "[transport] shared control subscription failed";
                } else {
                    impl_->shared_control_received.store(true);
                }
            }
        };
    control_rx.on_event_update = [this](const socom::Client_connector&, socom::Event_id event,
                                        socom::Payload payload) noexcept {
        const Impl::CallbackAdmission admission{*this};
        if (!admission.Entered() || event != 0U ||
            payload.data().size() != sizeof(AvailabilityControl)) {
            return;
        }
        AvailabilityControl message{};
        std::memcpy(&message, payload.data().data(), sizeof(message));
        const auto& header = message.header;
        if (message.token == 0U || message.operation > 2U || message.reserved != 0U ||
            header.kind != MessageHeader::Kind::kServiceState || header.reserved != 0U) {
            return;
        }
        if (!impl_->peer_alive.load()) {
            return;
        }
        for (std::size_t index = 0U; index < impl_->resources.size(); ++index) {
            auto& resource = impl_->resources[index];
            if (resource.key.provider_id != header.provider_id ||
                resource.key.service_id != header.service_id ||
                resource.key.instance_id != header.instance_id ||
                IsPublisher(role_, resource.direction) != (message.operation != 2U)) {
                continue;
            }
            if (message.operation == 0U) {
                const bool new_token = resource.peer_token.exchange(message.token) != message.token;
                if (new_token) {
                    resource.ack_token.store(0U);
                    resource.state_dirty.store(true);
                    RequestAvailabilityPublication(static_cast<ServiceIndex>(index));
                }
                // Same-token requests are covered by the existing bounded
                // snapshot retry schedule; do not restart or accelerate it.
            } else if (message.operation == 1U) {
                if (resource.peer_token.load() == message.token) {
                    resource.ack_generation.store(header.generation);
                    resource.ack_token.store(message.token);
                }
            } else {
                const std::lock_guard<std::mutex> ingress_lock{resource.ingress_mutex};
                const auto token = message.token;
                if (!impl_->peer_alive.load() || header.event_id > 1U ||
                    token != resource.receive_token.load()) {
                    return;
                }
                const bool available = header.event_id == 1U;
                // Serial-number comparison also tolerates uint32_t wraparound.
                if (resource.remote_state_known && resource.accepted_token.load() == token &&
                    (header.generation - resource.remote_generation) >= 0x80000000U) {
                    impl_->CountDrop(resource, "stale state snapshot");
                    return;
                }
                // A changed generation while still available implies a missed
                // withdrawal. Close the old lifecycle before opening the new one.
                if (resource.remote_available &&
                    (!available || resource.remote_generation != header.generation ||
                     resource.accepted_token.load() != token)) {
                    resource.remote_available = false;
                    OnAvailabilityIpc(resource.key, false);
                }
                score::mw::log::LogInfo()
                    << "[transport] availability received, service=" << resource.key.service_id
                    << ", instance=" << resource.key.instance_id << ", available=" << available
                    << ", generation=" << header.generation;
                resource.remote_generation = header.generation;
                resource.remote_state_known = true;
                if (available && !resource.remote_available) {
                    resource.remote_available = true;
                    OnAvailabilityIpc(resource.key, true);
                }
                resource.accepted_generation.store(header.generation);
                resource.accepted_token.store(token);
                RequestAvailabilityPublication(static_cast<ServiceIndex>(index));
            }
            return;
        }
    };
    auto rx = impl_->runtime->make_client_connector(
        socom::Service_interface_definition{ControlInterface(), socom::to_num_of_methods(0U),
                                            socom::to_num_of_events(1U)},
        incoming, std::move(control_rx));
    if (!rx.has_value()) {
        return score::Unexpected{rx.error()};
    }
    impl_->control_client = std::move(rx).value();
    for (std::size_t index = 0U; index < impl_->resources.size(); ++index) {
        auto& resource = impl_->resources[index];
        const socom::Service_instance instance{InstanceName(resource.key)};
        if (IsPublisher(role_, resource.direction)) {
            auto callbacks = EventServerCallbacks();
            // Not behind the callback door: the send path keeps working after
            // StopIngressAndDrain(). The connector is destroyed before the table, so this never
            // runs on a cleared table.
            callbacks.on_event_subscription_change =
                [this, index](socom::Enabled_server_connector&, socom::Event_id event_id,
                              socom::Event_state state) noexcept {
                    auto& resource = impl_->resources[index];

                    const bool subscribed = state == socom::Event_state::subscribed;

                    if (event_id != kDataEventId) {
                        return;
                    }
                    const bool previous = resource.peer_subscribed.exchange(subscribed);
                    if (previous == subscribed) {
                        return;
                    }
                    if (!subscribed) {
                        resource.ack_token.store(0U);
                    }
                    resource.state_dirty.store(true);
                    RequestAvailabilityPublication(static_cast<ServiceIndex>(index));

                    score::mw::log::LogInfo()
                        << "[transport] Subscription state changed"
                        << ", service=" << resource.key.service_id
                        << ", instance=" << resource.key.instance_id
                        << ", native_event=" << static_cast<unsigned>(event_id)
                        << ", previous=" << previous << ", current=" << subscribed
                        << ", state=" << static_cast<int>(state);
                };
            auto server = impl_->runtime->make_server_connector(
                EventServerDefinition(resource.direction), instance, std::move(callbacks));
            if (!server.has_value()) {
                score::mw::log::LogError()
                    << "[transport] creating the server connector of "
                    << ", provider=" << resource.key.provider_id
                    << ", service=" << resource.key.service_id
                    << ", instance=" << resource.key.instance_id << " failed";

                return score::Unexpected{server.error()};
            }
            resource.disabled_server = std::move(server).value();
        } else {
            auto callbacks = IgnoringClientCallbacks();
            // The callback knows its service by the index it captured: no search, and it can only
            // report the service of its own connector.
            callbacks.on_service_state_change =
                [this, index](const socom::Client_connector& connector, socom::Service_state state,
                              const socom::Server_service_interface_definition&) noexcept {
                    const Impl::CallbackAdmission admission{*this};
                    if (!admission.Entered()) {
                        return;
                    }
                    auto& resource = impl_->resources[index];
                    const SdKey& key = resource.key;

                    score::mw::log::LogInfo()
                        << "[DBG-NATIVE-SD]"
                        << ", service=" << key.service_id << ", instance=" << key.instance_id
                        << ", state=" << static_cast<int>(state);

                    if (state != socom::Service_state::available) {
                        const std::lock_guard<std::mutex> lock{resource.ingress_mutex};
                        const bool was_available = resource.remote_available;
                        resource.remote_available = false;
                        resource.remote_state_known = false;
                        resource.accepted_token.store(0U);
                        resource.receive_token.fetch_add(1U);
                        RequestAvailabilityPublication(static_cast<ServiceIndex>(index));
                        if (was_available) {
                            OnAvailabilityIpc(key, false);
                        }
                        return;
                    }
                    // Subscribe BEFORE reporting "available", so data can flow when the gateway
                    // reacts. SOCom drops a subscription when its service goes away, so this runs
                    // at every "available" (for example after a peer restart). Subscribe data;
                    // request the logical snapshot over shared control.
                    const auto subscribed =
                        connector.subscribe_event(kDataEventId, socom::Event_mode::update);
                    if (!subscribed.has_value()) {
                        score::mw::log::LogError()
                            << "[transport] subscribing to "
                            << ", provider=" << key.provider_id << ", service=" << key.service_id
                            << ", instance=" << key.instance_id
                            << " failed: " << subscribed.error().Message();

                        const std::lock_guard<std::mutex> lock{resource.ingress_mutex};
                        const bool was_available = resource.remote_available;
                        resource.remote_available = false;
                        resource.remote_state_known = false;
                        if (was_available) {
                            OnAvailabilityIpc(key, false);
                        }
                        return;
                    }

                    score::mw::log::LogInfo()
                        << "[transport] SOCom subscription succeeded"
                        << ", service=" << key.service_id << ", instance=" << key.instance_id;

                    // Native subscription is not application availability.
                    RequestAvailabilityPublication(static_cast<ServiceIndex>(index));
                };
            callbacks.on_event_update = [this, index](const socom::Client_connector&,
                                                      socom::Event_id event_id,
                                                      socom::Payload payload) noexcept {
                const Impl::CallbackAdmission admission{*this};
                if (!admission.Entered()) {
                    return;
                }
                auto& resource = impl_->resources[index];
                const std::lock_guard<std::mutex> ingress_lock{resource.ingress_mutex};
                const auto bytes = payload.data();
                if (bytes.size() < kMessageHeaderBytes) {
                    impl_->CountDrop(resource, "it is shorter than the transport header");
                    return;
                }
                MessageHeader header{};
                std::memcpy(&header, bytes.data(), kMessageHeaderBytes);
                const auto cdr = bytes.subspan(kMessageHeaderBytes);
                if (event_id != kDataEventId || header.kind != MessageHeader::Kind::kRouteData) {
                    impl_->CountDrop(resource, "invalid data event");
                    return;
                }
                if (!impl_->peer_alive.load() ||
                    resource.accepted_token.load() != resource.receive_token.load() ||
                    !resource.remote_state_known || !resource.remote_available ||
                    header.generation != resource.remote_generation || header.reserved != 0U) {
                    score::mw::log::LogWarn()
                        << "[DBG-LIFECYCLE]"
                        << ", service=" << resource.key.service_id
                        << ", instance=" << resource.key.instance_id
                        << ", state_known=" << resource.remote_state_known
                        << ", available=" << resource.remote_available
                        << ", expected_generation=" << resource.remote_generation
                        << ", received_generation=" << header.generation
                        << ", reserved=" << header.reserved;

                    impl_->CountDrop(resource, "data outside the announced logical lifecycle");
                    return;
                }
                const std::string_view reason = impl_->DropReason(resource, header, cdr.size());
                if (!reason.empty()) {
                    impl_->CountDrop(resource, reason);
                    return;
                }
                // The ids come from the table, not from the message: they are already checked.
                OnDdsDataIpc(resource.key.provider_id,
                             service::ServiceKey{resource.key.service_id, resource.key.instance_id},
                             header.event_id, service::ByteView{AsUint8(cdr.data()), cdr.size()});
            };

            const socom::Service_interface_definition client_config{
                DirectionInterface(resource.direction), socom::to_num_of_methods(0U),
                socom::to_num_of_events(1U)};

            auto client = impl_->runtime->make_client_connector(client_config, instance,
                                                                std::move(callbacks));

            if (!client.has_value()) {
                score::mw::log::LogError()
                    << "[transport] creating the client connector of "
                    << ", provider=" << resource.key.provider_id
                    << ", service=" << resource.key.service_id
                    << ", instance=" << resource.key.instance_id << " failed";

                return score::Unexpected{client.error()};
            }
            resource.client = std::move(client).value();
        }
    }
    return {};
}

void SocomTransport::RollbackStartup() noexcept {
    // Callers guarantee that both doors are closed: they never opened (failed PrepareStorage()),
    // or ReleaseResources() closed and drained them.
    // A failed preparation leaves nothing behind: the next PrepareStorage() starts from scratch.
    impl_->DestroyHeartbeat();
    impl_->DestroySocomObjects();
    impl_->resources.clear();
    pending_services_.clear();
    pending_head_ = pending_tail_ = pending_count_ = 0U;
    impl_->filled_resources = 0U;
    impl_->total_shm_bytes = 0U;
    prepared_.store(false);
}

score::Result<ServiceIndex> SocomTransport::ResolveService(
    service::ProviderId provider, service::ServiceId service_id, service::InstanceId instance,
    TransportDirection direction) const noexcept {
    if (!prepared_.load() || resources_released_.load()) {
        return Reject(DdsGwError::NotInitialized,
                      "ResolveService() before PrepareStorage() or after release");
    }

    // A one-time linear scan at initialization; the caller keeps the index.
    const SdKey key{provider, service_id, instance};
    for (std::size_t index = 0U; index < impl_->resources.size(); ++index) {
        const auto& resource = impl_->resources[index];
        if ((resource.key == key) && (resource.direction == direction)) {
            return static_cast<ServiceIndex>(index);
        }
    }
    score::mw::log::LogError() << "[transport] ResolveService(): " << provider << "_" << service_id
                               << "_" << instance << " " << DirectionName(direction)
                               << " is not configured";
    return Reject(DdsGwError::BadParameter,
                  "ResolveService(): the service is not configured for this direction");
}

// -----------------------------------------------------------------------------------------------
// Handlers and Start(): handlers first, then the callback door, then the binding.
// -----------------------------------------------------------------------------------------------

void SocomTransport::SetAvailabilityHandler(AvailabilityHandler handler) noexcept {
    const std::lock_guard<std::mutex> lock{callback_mutex_};
    RegisterHandler(availability_handler_, std::move(handler), impl_->handlers_frozen);
}

void SocomTransport::SetDataHandler(DataHandler handler) noexcept {
    const std::lock_guard<std::mutex> lock{callback_mutex_};
    RegisterHandler(data_handler_, std::move(handler), impl_->handlers_frozen);
}

void SocomTransport::SetLinkDownHandler(LinkHandler handler) {
    const std::lock_guard<std::mutex> lock{callback_mutex_};
    RegisterHandler(link_down_handler_, std::move(handler), impl_->handlers_frozen);
}

void SocomTransport::SetLinkUpHandler(LinkHandler handler) {
    const std::lock_guard<std::mutex> lock{callback_mutex_};
    RegisterHandler(link_up_handler_, std::move(handler), impl_->handlers_frozen);
}

/* Availability registration is already permitted
 * after successful PrepareStorage().
 *
 * Open incoming callback admission before
 * activating the binding because activation
 * can synchronously deliver notifications.
 */
score::Result<void> SocomTransport::Start() {
    const std::lock_guard<std::mutex> lock{lifecycle_mutex_};

    if (resources_released_.load() || stopping_.load()) {
        return Reject(DdsGwError::PreconditionNotMet, "Start() after shutdown");
    }

    if (!prepared_.load()) {
        return Reject(DdsGwError::NotInitialized, "Start() before PrepareStorage()");
    }

    if (started_.load()) {
        return Reject(DdsGwError::AlreadyInitialized, "Start() called twice");
    }

    if (impl_->start_failed) {
        return Reject(DdsGwError::PreconditionNotMet,
                      "Start() after a failed Start(): "
                      "create a new transport");
    }

    {
        const std::lock_guard<std::mutex> callback_lock{callback_mutex_};

        // Both roles require application availability
        // and data handlers.
        //
        // Only gatewayd generates process-level
        // connection notifications.
        if (!availability_handler_ || !data_handler_ ||
            ((role_ == TransportRole::kGatewayd) && (!link_up_handler_ || !link_down_handler_))) {
            return Reject(DdsGwError::PreconditionNotMet, "Start() needs the required handlers");
        }

        impl_->handlers_frozen = true;
        accepting_callbacks_ = true;
    }

    // Enable the shared control provider once, then the data providers.
    impl_->control_server =
        socom::Disabled_server_connector::enable(std::move(impl_->control_disabled));
    if (!impl_->control_server) {
        impl_->start_failed = true;
        {
            const std::lock_guard<std::mutex> lock{callback_mutex_};
            accepting_callbacks_ = false;
        }
        {
            const std::lock_guard<std::mutex> lock{send_mutex_};
            accepting_sends_ = false;
        }
        return Reject(DdsGwError::Error, "Start(): shared control enable failed");
    }
    for (auto& resource : impl_->resources) {
        if (!IsPublisher(role_, resource.direction)) {
            continue;
        }
        auto enabled =
            socom::Disabled_server_connector::enable(std::move(resource.disabled_server));
        if (!enabled) {
            impl_->start_failed = true;
            {
                const std::lock_guard<std::mutex> lock{callback_mutex_};
                accepting_callbacks_ = false;
            }
            {
                const std::lock_guard<std::mutex> lock{send_mutex_};
                accepting_sends_ = false;
            }
            return Reject(DdsGwError::Error, "Start(): persistent connector enable failed");
        }
        const std::lock_guard<std::mutex> lock{resource.data_mutex};
        resource.enabled_server = std::move(enabled);
    }

    const auto activated = ActivateBinding();

    if (!activated.has_value()) {
        impl_->start_failed = true;

        {
            const std::lock_guard<std::mutex> callback_lock{callback_mutex_};

            accepting_callbacks_ = false;
        }

        {
            const std::lock_guard<std::mutex> send_lock{send_mutex_};

            accepting_sends_ = false;
        }

        return activated;
    }

    started_.store(true, std::memory_order_release);

    try {
        impl_->heartbeat_stop.store(false);
        impl_->heartbeat_thread = std::thread{[this]() { impl_->RunHeartbeat(*this); }};
    } catch (const std::system_error&) {
        impl_->start_failed = true;
        started_.store(false);
        return Reject(DdsGwError::Error, "Failed to create heartbeat worker");
    }
    const auto monitor_started = StartConnectionMonitor();

    if (!monitor_started.has_value()) {
        impl_->start_failed = true;

        started_.store(false, std::memory_order_release);

        {
            const std::lock_guard<std::mutex> callback_lock{callback_mutex_};

            accepting_callbacks_ = false;
        }

        {
            const std::lock_guard<std::mutex> send_lock{send_mutex_};

            accepting_sends_ = false;
        }

        // The runtime owner must drain and destroy
        // this partially started transport.
        //
        // Do not destroy IPC resources while holding
        // lifecycle_mutex_ here.
        return monitor_started;
    }

    score::mw::log::LogInfo() << "[transport] " << RoleName(role_) << " started on channel '"
                              << config_.channel_name << "'";

    return {};
}

score::Result<void> SocomTransport::ActivateBinding() {
    if (role_ == TransportRole::kDdsd) {
        const auto started = impl_->binding_server->start();

        if (!started.has_value()) {
            score::mw::log::LogError() << "[transport] starting the IPC "
                                          "binding server failed: "
                                       << started.error().Message();

            return score::Unexpected{started.error()};
        }

        return {};
    }

    // Creating the native IPC binding client starts
    // connection establishment and automatic reconnection.
    //
    // Application service registrations created during
    // PrepareStorage() or local discovery are synchronized
    // by the native IPC binding.
    //
    // Gatewayd does not wait for DDSD to become available.

    const auto manifest = impl_->BuildBindingManifest();
    impl_->binding_client = ipc::create_client(
        *impl_->runtime, config_.channel_name, impl_->BuildBindingServices(role_), "gatewayd",
        score::cpp::span<const std::byte>{manifest.data(), manifest.size()});

    if (impl_->binding_client == nullptr) {
        return Reject(DdsGwError::Error, "creating the IPC binding client failed");
    }

    return {};
}

// -----------------------------------------------------------------------------------------------
// Callback admission and connection monitoring.
//
// Application service availability and data callbacks
// execute in the SOCom callback context.
//
// Process-level link-up and link-down notifications
// execute on the gatewayd connection-monitor thread.
//
// Both execution contexts participate in the same
// callback admission and shutdown drain mechanism.
// -----------------------------------------------------------------------------------------------

bool SocomTransport::TryEnterCallback() noexcept {
    const std::lock_guard<std::mutex> lock{callback_mutex_};
    if (!accepting_callbacks_) {
        return false;
    }
    ++in_flight_callbacks_;
    return true;
}

void SocomTransport::LeaveCallback() noexcept {
    const std::lock_guard<std::mutex> lock{callback_mutex_};
    SCORE_LANGUAGE_FUTURECPP_ASSERT(in_flight_callbacks_ > 0U);

    --in_flight_callbacks_;

    if (!accepting_callbacks_ && in_flight_callbacks_ == 0U) {
        callback_drained_.notify_all();
    }
}

// TODO(CONCURRENCY):
// SOCom link and availability handlers are currently invoked
// synchronously from the native SOCom callback context.
//
// A potential circular wait exists when an application thread
// holds an application-level mutex (e.g. publication_mutex_)
// while executing a blocking SOCom connector operation, and
// a SOCom callback attempts to acquire the same mutex.
//
// This may block IPC processing, service availability updates,
// reconnection and graceful shutdown.
//
// Future solution:
// Decouple application-level control processing from native
// SOCom callbacks using a bounded, preallocated control
// dispatch mechanism.
//
// The solution must preserve Offer/StopOffer ordering,
// connection generations, data readiness and callback
// lifetime guarantees without runtime heap allocation.

void SocomTransport::OnDdsdConnected() {
    // Called by the heartbeat worker outside native callback context.
    if (connected_.exchange(true, std::memory_order_acq_rel)) {
        return;
    }

    score::mw::log::LogInfo() << "[transport] " << RoleName(role_) << ": heartbeat IPC link up";

    link_up_handler_();
}

void SocomTransport::OnDdsdDisconnected() {
    // Report only an observed connected-to-disconnected
    // transition.

    if (!connected_.exchange(false, std::memory_order_acq_rel)) {
        return;
    }

    score::mw::log::LogInfo() << "[transport] " << RoleName(role_) << ": heartbeat IPC link down";

    // Common heartbeat loss path has already invalidated all resources.
    link_down_handler_();
}

void SocomTransport::OnAvailabilityIpc(SdKey key, bool available) {
    score::mw::log::LogInfo() << "[transport] " << RoleName(role_) << ": peer service"
                              << ", provider=" << key.provider_id << ", service=" << key.service_id
                              << ", instance=" << key.instance_id
                              << (available ? " available" : " not available");

    availability_handler_(key.provider_id, service::ServiceKey{key.service_id, key.instance_id},
                          available);
}

void SocomTransport::OnDdsDataIpc(service::ProviderId provider, service::ServiceKey service,
                                  service::EventId event, service::ByteView payload) {
    // Runs inside an admitted data callback, after the message was checked against its own
    // connector's service. The handler is frozen, so it is called in place. `payload` points into
    // shared memory and is valid only during this call. The binding holds its own lock now: the
    // scope makes the send functions refuse to run from here (see DataHandlerScope).
    const DataHandlerScope scope{*this};

    // TODO: Complete receive-side message validation before
    // forwarding serialized data to the upper layer.
    //
    // Validate the SOCom event ID, reserved header fields,
    // minimum CDR encapsulation size and all configured route
    // identifiers.
    //
    // Invalid messages must be discarded without invoking the
    // application data handler.
    data_handler_(provider, service, event, payload);
}

// -----------------------------------------------------------------------------------------------
// The send door and availability.
// -----------------------------------------------------------------------------------------------

bool SocomTransport::TryEnterSend() noexcept {
    const std::lock_guard<std::mutex> lock{send_mutex_};
    if (!accepting_sends_) {
        return false;
    }
    ++in_flight_sends_;
    return true;
}

void SocomTransport::LeaveSend() noexcept {
    const std::lock_guard<std::mutex> lock{send_mutex_};

    SCORE_LANGUAGE_FUTURECPP_ASSERT(in_flight_sends_ > 0U);

    --in_flight_sends_;

    if (!accepting_sends_ && in_flight_sends_ == 0U && outstanding_samples_ == 0U) {
        send_drained_.notify_all();
    }
}

void SocomTransport::RegisterOutstandingSample() noexcept {
    const std::lock_guard<std::mutex> lock{send_mutex_};

    ++outstanding_samples_;
}

void SocomTransport::ReleaseOutstandingSample() noexcept {
    const std::lock_guard<std::mutex> lock{send_mutex_};

    SCORE_LANGUAGE_FUTURECPP_ASSERT(outstanding_samples_ > 0U);

    --outstanding_samples_;

    if (!accepting_sends_ && in_flight_sends_ == 0U && outstanding_samples_ == 0U) {
        send_drained_.notify_all();
    }
}

void SocomTransport::ReleaseSampleLease(void* context) noexcept {
    auto* const transport = static_cast<SocomTransport*>(context);

    transport->ReleaseOutstandingSample();
}

score::Result<void> SocomTransport::SendAvailability(ServiceIndex service_index, bool available) {
    // Availability admission opens after PrepareStorage().
    //
    // Registration is permitted before Start() and
    // while the peer is disconnected.
    const Impl::SendAdmission admission{*this};

    if (!admission.Entered()) {
        return Reject(DdsGwError::PreconditionNotMet,
                      "SendAvailability(): outgoing admission closed");
    }

    if (t_data_handler_transport == this) {
        return Reject(DdsGwError::PreconditionNotMet,
                      "SendAvailability(): called from data handler");
    }

    if (service_index >= impl_->resources.size()) {
        return Reject(DdsGwError::BadParameter, "SendAvailability(): invalid service index");
    }

    auto& resource = impl_->resources[service_index];

    if (!IsPublisher(role_, resource.direction)) {
        return Reject(DdsGwError::BadParameter, "SendAvailability(): invalid service direction");
    }

    // No native connector operations from application discovery callbacks.
    const std::lock_guard<std::mutex> lock{resource.data_mutex};
    if (resource.service_available != available) {
        resource.service_available = available;
        ++resource.offer_generation;
        resource.ack_token.store(0U);
        score::mw::log::LogInfo() << "[transport] logical availability changed, service="
                                  << resource.key.service_id
                                  << ", instance=" << resource.key.instance_id
                                  << ", available=" << available
                                  << ", generation=" << resource.offer_generation;
    }
    // Unchanged state is also an explicit snapshot replay request.
    resource.state_dirty.store(true);
    RequestAvailabilityPublication(service_index);
    return {};
}

// -----------------------------------------------------------------------------------------------
// Shutdown. Each step is safe to call more than once and on a partly prepared transport.
// -----------------------------------------------------------------------------------------------

void SocomTransport::StopIngressAndDrain() noexcept {
    RequireOutsideOwnCallback(*this, "StopIngressAndDrain()");

    stopping_.store(true, std::memory_order_release);

    if (ingress_stopped_.load(std::memory_order_acquire)) {
        return;
    }

    // Prevent new application callbacks and new
    // connection notifications from being admitted.
    {
        const std::lock_guard<std::mutex> lock{callback_mutex_};

        accepting_callbacks_ = false;
    }

    // Stop the native connection monitor before
    // destroying handlers or the IPC binding.
    //
    // callback_mutex_ must not be held here because
    // an admitted monitor notification may still
    // need to leave callback admission.
    impl_->StopHeartbeat();
    StopConnectionMonitor();

    {
        std::unique_lock<std::mutex> lock{callback_mutex_};

        callback_drained_.wait(lock, [this]() { return in_flight_callbacks_ == 0U; });

        // All admitted callbacks have completed.
        // No new callbacks can be admitted.
        availability_handler_ = nullptr;
        data_handler_ = nullptr;
        link_down_handler_ = nullptr;
        link_up_handler_ = nullptr;

        ingress_stopped_.store(true, std::memory_order_release);
    }
}

void SocomTransport::ReleaseResources() noexcept {
    RequireOutsideOwnCallback(*this, "ReleaseResources()");

    if (resources_released_.load()) {
        return;
    }

    // Stop and drain application-facing ingress.
    // The underlying binding remains operational.
    StopIngressAndDrain();

    {
        std::unique_lock<std::mutex> send_lock{send_mutex_};

        // Prevent new Allocate(), SendSample() and
        // SendAvailability() operations from entering.
        accepting_sends_ = false;

        // Existing operations may still be completing.
        //
        // Outstanding samples may also exist outside
        // transport functions while producers serialize
        // or handle an error.
        //
        // Neither condition may remain active when
        // destroying the underlying SOCom resources.
        send_drained_.wait(
            send_lock, [this]() { return in_flight_sends_ == 0U && outstanding_samples_ == 0U; });
    }

    const std::lock_guard<std::mutex> lock{lifecycle_mutex_};

    started_.store(false);
    connected_.store(false);

    // No admitted send or application-owned writable
    // sample may access the resources from this point.
    RollbackStartup();

    // Publish completion only after resource destruction.
    resources_released_.store(true);
}

void SocomTransport::StopAndDrain() noexcept {
    RequireOutsideOwnCallback(*this, "StopAndDrain()");
    StopIngressAndDrain();
    ReleaseResources();
}

// -----------------------------------------------------------------------------------------------
// Data: the hot path. No search, no copy of the CDR, no log on success, one lock per service.
// -----------------------------------------------------------------------------------------------

score::Result<TransportSender::Sample> SocomTransport::Allocate(ServiceIndex service_index,
                                                                service::EventId event) noexcept {
    // Protect transport resources during allocation.
    const Impl::SendAdmission admission{*this};

    if (!admission.Entered()) {
        return Reject(DdsGwError::PreconditionNotMet, "Allocate(): outgoing admission closed");
    }

    // Availability registration is allowed before Start(),
    // but application data allocation is not.
    if (!started_.load()) {
        return Reject(DdsGwError::PreconditionNotMet, "Allocate(): transport not active");
    }

    // The native receive callback may execute while
    // SOCom holds its internal binding mutex.
    if (t_data_handler_transport == this) {
        return Reject(DdsGwError::PreconditionNotMet, "Allocate(): called from data handler");
    }

    if (service_index >= impl_->resources.size()) {
        return Reject(DdsGwError::BadParameter, "Allocate(): invalid service index");
    }

    auto& resource = impl_->resources[service_index];

    if (!IsPublisher(role_, resource.direction)) {
        return Reject(DdsGwError::BadParameter, "Allocate(): invalid service direction");
    }

    if (impl_->FindEvent(resource, event) == nullptr) {
        return Reject(DdsGwError::BadParameter, "Allocate(): event does not belong to service");
    }

    // Protect the enabled connector and its generation.
    const std::lock_guard<std::mutex> data_lock{resource.data_mutex};

    if (!impl_->peer_alive.load() || (role_ == TransportRole::kGatewayd && !connected_.load()) ||
        resource.enabled_server == nullptr || !resource.service_available ||
        resource.state_dirty.load() || !resource.Acknowledged()) {
        return impl_->RefuseSend(
            resource,
            ::dds::MakeError(DdsGwError::PreconditionNotMet, "the service is not offered"), true);
    }

    if (!resource.peer_subscribed.load() || !impl_->shared_control_subscribed.load() ||
        !impl_->shared_control_received.load()) {
        return impl_->RefuseSend(
            resource,
            ::dds::MakeError(DdsGwError::PreconditionNotMet,
                             "the peer has not subscribed to both IPC events yet"),
            true);
    }

    auto payload = resource.enabled_server->allocate_event_payload(kDataEventId);

    if (!payload.has_value()) {
        return impl_->RefuseSend(resource, payload.error(), false);
    }

    // IMPORTANT:
    // Register the sample lifetime before releasing
    // the Allocate() operation's SendAdmission.
    //
    // Even if shutdown has already closed admission,
    // this operation was previously admitted and must
    // register the successfully allocated sample.
    RegisterOutstandingSample();

    // Successful allocation does not mean successful
    // transmission.

    return TransportSample{
        std::move(payload.value()), this, &SocomTransport::ReleaseSampleLease, service_index, event,
        resource.offer_generation};
}

score::Result<void> SocomTransport::SendSample(ServiceIndex service_index, service::EventId event,
                                               Sample&& sample, std::size_t cdr_bytes) noexcept {
    // Declare admission before the owned sample.
    //
    // Local objects are destroyed in reverse order:
    // the sample must release its payload and lifetime
    // lease before this admission is released.
    const Impl::SendAdmission admission{*this};

    Sample owned{std::move(sample)};

    if (!admission.Entered()) {
        // The sample lifetime lease still protects
        // its SHM allocation until owned is destroyed.
        return Reject(DdsGwError::PreconditionNotMet, "SendSample(): outgoing admission closed");
    }

    if (!started_.load()) {
        return Reject(DdsGwError::PreconditionNotMet, "SendSample(): transport not active");
    }

    if (t_data_handler_transport == this) {
        return Reject(DdsGwError::PreconditionNotMet, "SendSample(): called from data handler");
    }

    // Reject moved-from or otherwise invalid samples.
    if (!owned.IsValid()) {
        return Reject(DdsGwError::BadParameter, "SendSample(): invalid sample");
    }

    // A sample must be submitted through the transport
    // that allocated its underlying SOCom payload.
    if (owned.owner_ != this) {
        return Reject(DdsGwError::BadParameter, "SendSample(): transport ownership mismatch");
    }

    // Validate the route before modifying the payload.
    if ((owned.service_index_ != service_index) || (owned.event_ != event)) {
        return Reject(DdsGwError::BadParameter, "SendSample(): service or event mismatch");
    }

    if (service_index >= impl_->resources.size()) {
        return Reject(DdsGwError::BadParameter, "SendSample(): invalid service index");
    }

    auto& resource = impl_->resources[service_index];

    if (!IsPublisher(role_, resource.direction)) {
        return Reject(DdsGwError::BadParameter, "SendSample(): invalid service direction");
    }

    const Impl::EventEntry* const entry = impl_->FindEvent(resource, event);

    if (entry == nullptr) {
        return Reject(DdsGwError::BadParameter, "SendSample(): unknown event");
    }

    // Validate both minimum and maximum CDR size.
    if ((cdr_bytes < kCdrEncapsulationBytes) || (cdr_bytes > entry->max_cdr_bytes)) {
        return Reject(DdsGwError::BadParameter, "SendSample(): invalid serialized CDR size");
    }

    const auto destination = owned.wdata();

    // Defensive capacity validation.
    if (destination.size() != resource.slot_bytes) {
        return Reject(DdsGwError::BadParameter, "SendSample(): invalid SHM slot capacity");
    }

    // Subtraction avoids overflowing size_t when
    // validating header size plus CDR length.
    if ((destination.size() < kMessageHeaderBytes) ||
        (cdr_bytes > destination.size() - kMessageHeaderBytes)) {
        return Reject(DdsGwError::BadParameter, "SendSample(): payload exceeds slot capacity");
    }

    // Write the IPC header into the already allocated
    // SOCom shared memory. No CDR copy is required.
    const MessageHeader header{MessageHeader::Kind::kRouteData,
                               resource.key.provider_id,
                               resource.key.service_id,
                               resource.key.instance_id,
                               event,
                               0U,
                               static_cast<std::uint32_t>(owned.generation_)};

    std::memcpy(destination.data(), &header, kMessageHeaderBytes);

    // Publish only the actual used bytes.
    if (!owned.payload_->shrink(kMessageHeaderBytes + cdr_bytes)) {
        return Reject(DdsGwError::Error, "SendSample(): shrinking the sample failed");
    }

    // Protect connector ownership and service generation
    // for the complete update_event() operation.
    const std::lock_guard<std::mutex> data_lock{resource.data_mutex};

    if (!impl_->peer_alive.load() || (role_ == TransportRole::kGatewayd && !connected_.load()) ||
        resource.enabled_server == nullptr || !resource.service_available ||
        resource.state_dirty.load() || !resource.Acknowledged()) {
        return impl_->RefuseSend(resource,
                                 ::dds::MakeError(DdsGwError::PreconditionNotMet,
                                                  "the service was withdrawn after Allocate()"),
                                 true);
    }

    // Reject samples allocated during an earlier
    // service OfferService lifecycle.
    if (owned.generation_ != resource.offer_generation) {
        return Reject(DdsGwError::PreconditionNotMet, "SendSample(): stale service generation");
    }

    // The peer may have unsubscribed while the caller
    // was serializing into the allocated SHM slot.
    if (!resource.peer_subscribed.load() || !impl_->shared_control_subscribed.load() ||
        !impl_->shared_control_received.load()) {
        return impl_->RefuseSend(
            resource,
            ::dds::MakeError(DdsGwError::PreconditionNotMet,
                             "the peer unsubscribed from an IPC event after Allocate()"),
            true);
    }

    // Transfer the underlying writable SOCom payload
    // to the enabled connector.
    const auto sent =
        resource.enabled_server->update_event(kDataEventId, std::move(*owned.payload_));

    if (!sent.has_value()) {
        return impl_->RefuseSend(resource, sent.error(), false);
    }

    // Transmission has recovered only after successful
    // submission to SOCom.
    impl_->SendWorks(resource);

    return {};
}

/**
 * @brief Get the configured outgoing payload capacity
 *        for one service instance.
 */
score::Result<std::size_t> SocomTransport::MaxPayloadBytes(
    ServiceIndex service_index) const noexcept {
    if (!prepared_.load() || resources_released_.load()) {
        return Reject(DdsGwError::NotInitialized,
                      "MaxPayloadBytes() before PrepareStorage() or after release");
    }
    if (service_index >= impl_->resources.size()) {
        return Reject(DdsGwError::BadParameter, "MaxPayloadBytes(): invalid service index");
    }
    const auto& resource = impl_->resources[service_index];
    if (!IsPublisher(role_, resource.direction)) {
        return Reject(DdsGwError::BadParameter,
                      "MaxPayloadBytes(): this daemon does not send this service");
    }
    return resource.max_cdr_bytes;
}

bool SocomTransport::IsReady() const noexcept {
    if (!started_.load(std::memory_order_acquire) || stopping_.load(std::memory_order_acquire)) {
        return false;
    }

    if (role_ == TransportRole::kDdsd) {
        // DDSD's native IPC server is operational
        // independently of connected IPC clients.
        return true;
    }

    // Gatewayd additionally requires an observed
    // heartbeat IPC connection.
    return connected_.load(std::memory_order_acquire);
}

}  // namespace dds_gateway::network
