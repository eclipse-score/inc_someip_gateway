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
// Slice 5 (v2 interfaces): the peer daemon of the crash tests, as a separate program, so that a
// test can kill it with SIGKILL: no destructor runs, no service is withdrawn, only its socket
// closes (see SocomTransportCrashTest.cpp).
//
//   socom_transport_peer <channel_name> ddsd|gatewayd
//
// ddsd offers camera, gatewayd offers front_door (the services of MakeTestSetup()). Once linked
// and subscribed, it sends one sample every 10 ms. It runs until it is killed, at most 60 s.

#include "score/dds_gateway/test/unit-test/network/SocomTransportTestUtils.h"

#if defined(__linux__)
#include <sys/prctl.h>
#endif

#include <chrono>
#include <csignal>
#include <string>
#include <string_view>
#include <thread>
#include <utility>

int main(int argc, char** argv)
{
    using namespace dds_gateway::network;
    using namespace dds_gateway::network::test;

#if defined(__linux__)
    // Dies together with the test program, even if the test crashes before it kills this one.
    (void)prctl(PR_SET_PDEATHSIG, SIGKILL);
#endif
    if (argc != 3)
    {
        return 2;
    }
    const bool is_ddsd = (std::string_view{argv[2]} == "ddsd");

    TransportConfig config;
    config.channel_name = argv[1];
    auto created = SocomTransport::Create(is_ddsd ? TransportRole::kDdsd : TransportRole::kGatewayd, config);
    if (!created.has_value())
    {
        return 3;
    }
    auto transport = std::move(created).value();
    const auto setup = MakeTestSetup();
    if (!transport->PrepareStorage(setup.config, setup.types, setup.capacity).has_value())
    {
        return 4;
    }
    RegisterNoOpHandlers(*transport);
    if (!transport->Start().has_value())
    {
        return 5;
    }

    const ServiceIndex index = is_ddsd ? kCamera : kFrontDoor;
    constexpr dds_gateway::service::EventId kEvent = 1U;
    const auto cdr = Pattern(is_ddsd ? kImageBytes : kDoorStatusBytes);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{60};
    while (std::chrono::steady_clock::now() < deadline)
    {
        // Refused until the link is up, then an early return; the send is refused until the
        // test's daemon has subscribed.
        (void)transport->SendAvailability(index, true);
        (void)SendCdr(*transport, index, kEvent, cdr);
        std::this_thread::sleep_for(std::chrono::milliseconds{10});
    }
    return 0;
}
