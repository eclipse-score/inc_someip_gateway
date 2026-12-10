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
// Test application of the local-service integration tests: offers one instance of the probe
// service (two events: DoorEvent and ProbeEvent) and publishes both events every 200 ms.
//
//   probe_publisher <path/to/mw_com_config.json> <instance_specifier>
//
// The instance specifier selects the instance (and through it the service type) in the mw::com
// configuration, so several instances or services run as several processes of this program.
// Like the example mwcom_publisher (app_a), it logs its manifest and its offer, and prints every
// published value ("Published AlignmentProbe{...}"), so a test can compute the bytes gatewayd must
// receive and produce.

#include "score/dds_gateway/test/integration-test/local_service/probe_interface.h"

#include <score/mw/com/runtime.h>
#include <score/mw/com/types.h>
#include <score/mw/log/logging.h>

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>
#include <thread>

namespace {

using dds_gateway::integration_test::AlignmentProbe;
using dds_gateway::integration_test::DoorStatus;
using ProbeSkeleton = score::mw::com::AsSkeleton<dds_gateway::integration_test::ProbeServiceInterface>;

std::atomic<bool> g_shutdown_requested{false};

void SignalHandler(int signum)
{
    if ((signum == SIGINT) || (signum == SIGTERM))
    {
        g_shutdown_requested.store(true, std::memory_order_release);
    }
}

/// Distinct bytes in every member, so that a byte in the wrong place is visible in a dump.
AlignmentProbe MakeProbe(std::uint64_t counter)
{
    AlignmentProbe probe{};
    probe.u8_first = static_cast<std::uint8_t>(counter & 0xFFU);
    probe.u32 = 0x11223344U;
    probe.u8_second = 0x77U;
    probe.u16 = 0x5566U;
    probe.u64 = 0x8899AABBCCDDEEFFULL;
    probe.flag = (counter % 2U) == 1U;
    return probe;
}

}  // namespace

int main(int argc, char* argv[])
{
    if (argc != 3)
    {
        std::cerr << "Usage: " << argv[0] << " <path/to/mw_com_config.json> <instance_specifier>\n";
        return EXIT_FAILURE;
    }
    const std::string instance_name{argv[2]};

    std::signal(SIGINT, SignalHandler);
    std::signal(SIGTERM, SignalHandler);

    score::mw::com::runtime::InitializeRuntime(
        score::mw::com::runtime::RuntimeConfiguration{score::filesystem::Path{std::string{argv[1]}}});
    score::mw::log::LogInfo() << "[probe] LoLa runtime initialized with manifest: " << std::string_view{argv[1]};

    auto specifier = score::mw::com::InstanceSpecifier::Create(std::string{instance_name});
    if (!specifier.has_value())
    {
        score::mw::log::LogError() << "[probe] InstanceSpecifier::Create failed: " << specifier.error().Message();
        return EXIT_FAILURE;
    }
    auto skeleton_result = ProbeSkeleton::Create(specifier.value());
    if (!skeleton_result.has_value())
    {
        score::mw::log::LogError() << "[probe] Skeleton::Create failed: " << skeleton_result.error().Message();
        return EXIT_FAILURE;
    }
    auto skeleton = std::move(skeleton_result).value();
    const auto offered = skeleton.OfferService();
    if (!offered.has_value())
    {
        score::mw::log::LogError() << "[probe] OfferService failed: " << offered.error().Message();
        return EXIT_FAILURE;
    }
    score::mw::log::LogInfo() << "[probe] Offering " << instance_name << " (events DoorEvent and ProbeEvent)";

    std::uint64_t counter{0U};
    while (!g_shutdown_requested.load(std::memory_order_acquire))
    {
        ++counter;

        auto door = skeleton.DoorEvent_.Allocate();
        if (!door.has_value())
        {
            score::mw::log::LogError() << "[probe] DoorEvent Allocate failed: " << door.error().Message();
        }
        else
        {
            auto sample = std::move(door).value();
            sample->door_id = static_cast<std::uint8_t>(counter & 0xFFU);
            sample->is_open = (counter % 2U) == 1U;
            const DoorStatus sent = *sample;
            const auto send_result = skeleton.DoorEvent_.Send(std::move(sample));
            if (!send_result.has_value())
            {
                score::mw::log::LogError() << "[probe] DoorEvent Send failed: " << send_result.error().Message();
            }
            else
            {
                std::cout << "[probe] " << instance_name << " Published DoorStatus{door_id="
                          << static_cast<unsigned>(sent.door_id) << ", is_open=" << (sent.is_open ? "true" : "false")
                          << "}" << std::endl;
            }
        }

        auto probe = skeleton.ProbeEvent_.Allocate();
        if (!probe.has_value())
        {
            score::mw::log::LogError() << "[probe] ProbeEvent Allocate failed: " << probe.error().Message();
        }
        else
        {
            auto sample = std::move(probe).value();
            *sample = MakeProbe(counter);
            const AlignmentProbe sent = *sample;
            const auto send_result = skeleton.ProbeEvent_.Send(std::move(sample));
            if (!send_result.has_value())
            {
                score::mw::log::LogError() << "[probe] ProbeEvent Send failed: " << send_result.error().Message();
            }
            else
            {
                std::cout << "[probe] " << instance_name << " Published AlignmentProbe{u8_first="
                          << static_cast<unsigned>(sent.u8_first) << ", u32=" << sent.u32
                          << ", u8_second=" << static_cast<unsigned>(sent.u8_second) << ", u16=" << sent.u16
                          << ", u64=" << sent.u64 << ", flag=" << (sent.flag ? "true" : "false") << "}" << std::endl;
            }
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(200));
    }

    std::cout << "[probe] " << instance_name << " Shutting down." << std::endl;
    skeleton.StopOfferService();
    return EXIT_SUCCESS;
}
