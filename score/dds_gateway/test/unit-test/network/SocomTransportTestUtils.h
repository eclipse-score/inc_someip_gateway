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
#ifndef DDS_GATEWAY_TEST_UNIT_TEST_NETWORK_SOCOM_TRANSPORT_TEST_UTILS_H
#define DDS_GATEWAY_TEST_UNIT_TEST_NETWORK_SOCOM_TRANSPORT_TEST_UTILS_H

#include <gtest/gtest.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <random>
#include <string>
#include <thread>
#include <filesystem>
#include <fstream>
#include <utility>
#include <vector>

#include "score/mw/com/runtime.h"
#include "score/mw/com/impl/runtime.h"

#include "score/dds_gateway/include/configparser/Config.h"
#include "score/dds_gateway/include/error/DdsGwError.h"
#include "score/dds_gateway/include/network/SocomTransport.h"
#include "score/dds_gateway/include/runtime/RuntimeCapacity.h"
#include "score/dds_gateway/include/types/DynamicType.h"
#include "score/dds_gateway/include/types/TypeRegistry.h"

namespace dds_gateway::network::test {

inline void StopHeartbeatOffers() {
    for (const char* name : {"bridged_dds_gw_heartbeat_g2d", "bridged_dds_gw_heartbeat_d2g", "test_gw_channel"}) {
        auto spec = score::mw::com::InstanceSpecifier::Create(name);
        if (spec.has_value()) {
            auto ids = score::mw::com::runtime::ResolveInstanceIDs(spec.value());
            if (ids.has_value()) {
                for (const auto& id : ids.value()) {
                    (void)score::mw::com::impl::Runtime::getInstance().GetServiceDiscovery().StopOfferService(id);
                }
            }
        }
    }
}

/// message_passing sends with sendmsg() WITHOUT MSG_NOSIGNAL. When one end of a loopback test is
/// destroyed, the other end may still write to the closed socket, and the default action of
/// SIGPIPE kills the whole test program (exit code 141). The binding's own tests ignore SIGPIPE
/// for the same reason (gateway_ipc_binding/test/main.cpp). (Runs once, before main().)
inline const bool kSigpipeIgnored = []() {
    std::signal(SIGPIPE, SIG_IGN);
    std::error_code ec;
    std::filesystem::create_directories("etc", ec);
    std::ofstream ofs("etc/mw_com_config.json");
    ofs << "{\n"
           "  \"global\": {\n"
           "    \"applicationID\": 20001\n"
           "  },\n"
           "  \"serviceTypes\": [\n"
           "    {\n"
           "      \"serviceTypeName\": \"/score/someip/SomeipdService\",\n"
           "      \"version\": { \"major\": 1, \"minor\": 0 },\n"
           "      \"bindings\": [\n"
           "        {\n"
           "          \"binding\": \"SHM\",\n"
           "          \"serviceId\": 6400,\n"
           "          \"methods\": [\n"
           "            { \"methodName\": \"AddServiceConfiguration\", \"methodId\": 1 }\n"
           "          ]\n"
           "        }\n"
           "      ]\n"
           "    }\n"
           "  ],\n"
           "  \"serviceInstances\": [\n"
           "    {\n"
           "      \"instanceSpecifier\": \"test_gw_channel\",\n"
           "      \"serviceTypeName\": \"/score/someip/SomeipdService\",\n"
           "      \"version\": { \"major\": 1, \"minor\": 0 },\n"
           "      \"instances\": [\n"
           "        {\n"
           "          \"instanceId\": 1,\n"
           "          \"asil-level\": \"QM\",\n"
           "          \"binding\": \"SHM\",\n"
           "          \"methods\": [\n"
           "            { \"methodName\": \"AddServiceConfiguration\", \"queueSize\": 1 }\n"
           "          ]\n"
           "        }\n"
           "      ]\n"
           "    }\n"
           "  ]\n"
           "}";
    ofs.close();
    return true;
}();

/// A valid transport configuration with a channel name that no other test uses.
///
/// The transport derives the socket name AND every shared-memory name from channel_name, so a
/// unique channel name isolates a test completely. The name is process id + random token +
/// counter: Bazel runs parallel copies of a test in separate PID namespaces, where every copy can
/// get the SAME small pid, while abstract socket names and /dev/shm are shared between them.
inline TransportConfig MakeTestConfig() {
    TransportConfig config;
    config.channel_name = "test_gw_channel";
    return config;
}

/// Provider id of the test gateway (gatewayd's local_provider_id).
inline constexpr service::ProviderId kProvider = 7U;

/// XCDR1 bounds of the test datatypes.
inline constexpr std::size_t kDoorStatusBytes = 32U;
inline constexpr std::size_t kDoorConfigBytes = 80U;
inline constexpr std::size_t kImageBytes = 1000U;

/// Adds one compiled datatype whose default representation (XCDR1) has the bound `max_cdr_bytes`.
inline void AddType(dds::TypeRegistry& types, const std::string& id, std::size_t max_cdr_bytes) {
    dds::TypeSizeBounds bounds{};
    bounds.native_bytes = max_cdr_bytes;
    bounds.max_xcdr1_bytes = max_cdr_bytes;
    bounds.supports_xcdr1 = true;
    auto type = std::make_unique<dds::DynamicType>(id, id, id, dds::DataRepresentation::kXcdr1, 1U,
                                                   std::vector<dds::DynamicMember>{}, bounds);
    ASSERT_TRUE(types.Add(std::move(type)).has_value());
}

inline config::EventGroup Event(service::EventId event_id, const std::string& type_id,
                                std::uint32_t queue_depth = 1U) {
    config::EventGroup event;
    event.event_id = event_id;
    event.event_name = "event_" + std::to_string(event_id);
    event.data_type_id = type_id;
    event.queue_depth = queue_depth;
    return event;
}

inline config::ServiceGroup Service(service::ServiceId service_id, service::InstanceId instance_id,
                                    std::vector<config::EventGroup> events) {
    config::ServiceGroup group;
    group.key = service::ServiceKey{service_id, instance_id};
    group.instance_specifier =
        "test/service_" + std::to_string(service_id) + "_" + std::to_string(instance_id);
    group.events = std::move(events);
    return group;
}

/// The capacity that matches `config`, as ConfigParser would fill it.
inline runtime::RuntimeCapacity MakeCapacity(const config::ParsedConfig& config) {
    runtime::RuntimeCapacity capacity;
    capacity.local_services = config.local_services.size();
    capacity.remote_services = config.remote_services.size();
    return capacity;
}

/// Everything PrepareStorage() needs.
struct TestSetup {
    config::ParsedConfig config;
    dds::TypeRegistry types;
    runtime::RuntimeCapacity capacity;
};

/// The test configuration. gatewayd (provider 7) offers two local services (mw::com -> DDS) and
/// consumes one remote service (DDS -> mw::com):
///
///   index 0  front_door {5,1}  DoorStatus 32 B + DoorConfig 80 B, queue depth 1 -> 2 slots of 96 B
///   index 1  rear_door  {5,2}  DoorStatus 32 B, queue depth 4                   -> 4 slots of 48 B
///   index 2  camera     {6,1}  Image 1000 B, queue depth 1                       -> 2 slots of
///   1016 B
///
/// A slot is AlignUp(12-byte header + largest CDR bound, 8). The slot count is the largest queue
/// depth of the service's events, kept within [min_slots_per_service, max_slots_per_service].
///
/// `door_config_bytes` lets a test give one daemon a different DoorConfig bound than the other.
inline TestSetup MakeTestSetup(std::size_t door_config_bytes = kDoorConfigBytes) {
    TestSetup setup;
    AddType(setup.types, "DoorStatus", kDoorStatusBytes);
    AddType(setup.types, "DoorConfig", door_config_bytes);
    AddType(setup.types, "Image", kImageBytes);

    setup.config.local_provider_id = kProvider;
    setup.config.local_services = {
        Service(5U, 1U, {Event(1U, "DoorStatus"), Event(2U, "DoorConfig")}),
        Service(5U, 2U, {Event(1U, "DoorStatus", 4U)}),
    };
    setup.config.remote_services = {
        Service(6U, 1U, {Event(1U, "Image")}),
    };
    setup.capacity = MakeCapacity(setup.config);
    return setup;
}

/// The two 1-byte regions of the control link, which every daemon creates.
inline constexpr std::size_t kControlShmBytes = 2U;

/// Shared memory that each daemon creates for the test configuration: the real pool of every
/// service it sends, a 1-slot x 1-byte region for every service it receives, and the control link.
inline constexpr std::size_t kGatewaydShmBytes =
    (2U * 96U) + (4U * 48U) + 1U + kControlShmBytes;                                     // 387
inline constexpr std::size_t kDdsdShmBytes = 1U + 1U + (2U * 1016U) + kControlShmBytes;  // 2036

/// True when `error` carries the gateway error code `code`.
inline bool IsGatewayError(const score::result::Error& error, ::dds::DdsGwError code) {
    return error == ::dds::MakeError(code);
}

/// Creates a transport and prepares it with `setup`; returns nullptr (and fails the test) if a
/// step fails.
inline std::unique_ptr<SocomTransport> PreparedOrFail(TransportRole role,
                                                      const TransportConfig& config,
                                                      const TestSetup& setup = MakeTestSetup()) {
    StopHeartbeatOffers();
    auto created = SocomTransport::Create(role, config);
    EXPECT_TRUE(created.has_value());
    if (!created.has_value()) {
        return nullptr;
    }
    auto transport = std::move(created).value();
    const auto prepared = transport->PrepareStorage(setup.config, setup.types, setup.capacity);
    EXPECT_TRUE(prepared.has_value());
    return prepared.has_value() ? std::move(transport) : nullptr;
}

/// The services of MakeTestSetup(): their indexes (the same in both daemons) and their keys.
inline constexpr ServiceIndex kFrontDoor = 0U;
inline constexpr ServiceIndex kRearDoor = 1U;
inline constexpr ServiceIndex kCamera = 2U;
inline constexpr SdKey kFrontDoorKey{kProvider, 5U, 1U};
inline constexpr SdKey kRearDoorKey{kProvider, 5U, 2U};
inline constexpr SdKey kCameraKey{kProvider, 6U, 1U};

/// One call of the availability handler.
struct AvailabilityChange {
    SdKey key{};
    bool available{false};
};

/// One call of the data handler. The bytes are copied: the ByteView points into shared memory and
/// is valid only during the call.
struct ReceivedMessage {
    SdKey key{};
    service::EventId event{};
    std::vector<std::uint8_t> cdr;
};

/// Counts how often the transport calls each handler, and records the availability changes.
///
/// Declare it BEFORE the transports that use it: their threads call into it until the transports
/// are destroyed, and C++ destroys local variables in reverse order of declaration.
struct HandlerCounts {
    std::atomic<int> link_up{0};
    std::atomic<int> link_down{0};
    std::atomic<int> availability{0};
    std::atomic<int> data{0};

    std::mutex mutex;  // guards availability_changes and messages
    std::vector<AvailabilityChange> availability_changes;
    std::vector<ReceivedMessage> messages;

    std::vector<ReceivedMessage> Messages() {
        const std::lock_guard<std::mutex> lock{mutex};
        return messages;
    }

    /// How often `available` was reported for `key`.
    int CountOf(const SdKey& key, bool available) {
        const std::lock_guard<std::mutex> lock{mutex};
        int count{0};
        for (const auto& change : availability_changes) {
            if ((change.key == key) && (change.available == available)) {
                ++count;
            }
        }
        return count;
    }
};

inline void RegisterCountingHandlers(SocomTransport& transport, HandlerCounts& counts) {
    transport.SetLinkUpHandler([&counts]() { counts.link_up.fetch_add(1); });
    transport.SetLinkDownHandler([&counts]() { counts.link_down.fetch_add(1); });
    transport.SetAvailabilityHandler(
        [&counts](service::ProviderId provider, service::ServiceKey service, bool available) {
            {
                const std::lock_guard<std::mutex> lock{counts.mutex};
                counts.availability_changes.push_back(AvailabilityChange{
                    SdKey{provider, service.service_id, service.instance_id}, available});
            }
            counts.availability.fetch_add(1);
        });
    transport.SetDataHandler([&counts](service::ProviderId provider, service::ServiceKey service,
                                       service::EventId event, service::ByteView cdr) {
        {
            const std::lock_guard<std::mutex> lock{counts.mutex};
            counts.messages.push_back(
                ReceivedMessage{SdKey{provider, service.service_id, service.instance_id}, event,
                                std::vector<std::uint8_t>(cdr.data, cdr.data + cdr.size)});
        }
        counts.data.fetch_add(1);
    });
}

/// Four handlers that do nothing: for tests that only need Start() to succeed.
inline void RegisterNoOpHandlers(SocomTransport& transport) {
    transport.SetLinkUpHandler([]() {});
    transport.SetLinkDownHandler([]() {});
    transport.SetAvailabilityHandler([](service::ProviderId, service::ServiceKey, bool) {});
    transport.SetDataHandler(
        [](service::ProviderId, service::ServiceKey, service::EventId, service::ByteView) {});
}

/// How long a link change may take on a loaded test machine.
inline constexpr std::chrono::seconds kLinkTimeout{10};

/// Time given to a duplicate or unexpected callback to show up before a test counts.
inline constexpr std::chrono::milliseconds kSettleTime{300};

/// Polls `condition` until it is true or `timeout` has passed. Returns the last result.
template <typename Condition>
bool WaitUntil(Condition condition, std::chrono::milliseconds timeout) {
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (!condition()) {
        if (std::chrono::steady_clock::now() >= deadline) {
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds{5});
    }
    return true;
}

/// Both daemons of one gateway, in one test program.
struct LinkedPair {
    std::unique_ptr<SocomTransport> ddsd;
    std::unique_ptr<SocomTransport> gatewayd;
};

/// Prepares and starts ddsd (listens) and gatewayd (dials) with counting handlers, and waits until
/// both report link up. The counts must be declared before the returned pair.
inline LinkedPair StartLinkedPair(const TransportConfig& config, HandlerCounts& ddsd_counts,
                                  HandlerCounts& gatewayd_counts,
                                  const TestSetup& setup = MakeTestSetup()) {
    LinkedPair pair{PreparedOrFail(TransportRole::kDdsd, config, setup),
                    PreparedOrFail(TransportRole::kGatewayd, config, setup)};
    if ((pair.ddsd == nullptr) || (pair.gatewayd == nullptr)) {
        return LinkedPair{};
    }
    RegisterCountingHandlers(*pair.ddsd, ddsd_counts);
    RegisterCountingHandlers(*pair.gatewayd, gatewayd_counts);
    EXPECT_TRUE(pair.ddsd->Start().has_value());
    EXPECT_TRUE(pair.gatewayd->Start().has_value());
    EXPECT_TRUE(WaitUntil(
        [&]() {
            return (ddsd_counts.link_up.load() == 1) && (gatewayd_counts.link_up.load() == 1);
        },
        kLinkTimeout));
    return pair;
}

/// Offers `index` from `sender` and waits until the peer has subscribed, which is when Allocate()
/// starts to work (a short moment after the offer). True on success.
inline bool OfferAndWaitForSubscriber(SocomTransport& sender, ServiceIndex index,
                                      service::EventId event) {
    if (!sender.SendAvailability(index, true).has_value()) {
        return false;
    }
    return WaitUntil([&]() { return sender.Allocate(index, event).has_value(); }, kLinkTimeout);
}

/// Allocates a sample, writes `cdr` after the 12-byte header and sends it.
inline score::Result<void> SendCdr(SocomTransport& sender, ServiceIndex index,
                                   service::EventId event, const std::vector<std::uint8_t>& cdr) {
    auto sample = sender.Allocate(index, event);
    if (!sample.has_value()) {
        return score::Unexpected{sample.error()};
    }
    std::memcpy(sample.value().wdata().data() + kMessageHeaderBytes, cdr.data(), cdr.size());
    return sender.SendSample(index, event, std::move(sample).value(), cdr.size());
}

/// `size` bytes 1, 2, 3, ... (wrapping), so a shifted or cut copy is visible.
inline std::vector<std::uint8_t> Pattern(std::size_t size) {
    std::vector<std::uint8_t> bytes(size);
    for (std::size_t i = 0U; i < size; ++i) {
        bytes[i] = static_cast<std::uint8_t>((i % 251U) + 1U);
    }
    return bytes;
}

}  // namespace dds_gateway::network::test

#endif  // DDS_GATEWAY_TEST_UNIT_TEST_NETWORK_SOCOM_TRANSPORT_TEST_UTILS_H
