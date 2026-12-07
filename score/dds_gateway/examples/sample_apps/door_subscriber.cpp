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
/*
 * Consumes ONLY app_b/DoorStatus (service 100). Split out of mwcom_subscriber so
 * that losing one producer is observable on exactly one consumer: when service
 * 100 dies this process must go quiet while window_subscriber keeps printing.
 */
#include <array>
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <string>
#include <thread>

#include <score/mw/com/runtime.h>
#include <score/mw/com/types.h>
#include <score/mw/log/logging.h>

#include "interface.h"

namespace {
std::atomic<bool> g_shutdown_requested{false};
void SignalHandler(int signum) {
    if (signum == SIGINT || signum == SIGTERM) {
        g_shutdown_requested.store(true, std::memory_order_release);
    }
}
}  // namespace

int main(int argc, char* argv[]) {
    if (argc != 2) {
        std::cerr << "Usage: " << argv[0] << " <path/to/mw_com_config.json>\n";
        return EXIT_FAILURE;
    }
    const std::string mw_com_config_path = argv[1];

    std::signal(SIGINT, SignalHandler);
    std::signal(SIGTERM, SignalHandler);

    score::mw::com::runtime::InitializeRuntime(score::mw::com::runtime::RuntimeConfiguration{
        score::filesystem::Path{mw_com_config_path}});
    score::mw::log::LogInfo() << "[door_sub] LoLa runtime initialized";

    auto specifier_result =
        score::mw::com::InstanceSpecifier::Create(std::string("app_b/DoorStatus"));
    if (!specifier_result.has_value()) {
        score::mw::log::LogError() << "[door_sub] InstanceSpecifier::Create failed: "
                                   << specifier_result.error().Message();
        return EXIT_FAILURE;
    }

    score::mw::log::LogInfo() << "[door_sub] Looking for app_b/DoorStatus...";
    using DoorServiceProxy = score::mw::com::AsProxy<com::example::DoorServiceInterface>;

    // StartFindService is async. Leaving StopFindService out on purpose: the
    // callback must fire again when the producer is killed and restarted, which
    // is the whole point of this binary.
    auto find_result = DoorServiceProxy::StartFindService(
        [](auto handles, auto) {
            if (handles.empty()) {
                score::mw::log::LogInfo() << "[door_sub] app_b/DoorStatus went away";
                return;
            }
            auto proxy_result = DoorServiceProxy::Create(handles.front());
            if (!proxy_result.has_value()) {
                score::mw::log::LogError() << "[door_sub] Proxy::Create failed: "
                                           << proxy_result.error().Message();
                return;
            }
            // static, not `new`: the handler re-fires on every restart of the
            // producer, and the old proxy must be released before the new one.
            static std::unique_ptr<DoorServiceProxy> proxy;
            proxy = std::make_unique<DoorServiceProxy>(std::move(proxy_result).value());
            auto* const raw = proxy.get();
            raw->DoorEvent_.SetReceiveHandler([raw]() {
                raw->DoorEvent_.GetNewSamples(
                    [](score::mw::com::SamplePtr<com::example::DoorStatus> sample) {
                        score::mw::log::LogInfo()
                            << "[door_sub] Received DoorStatus{door_id="
                            << static_cast<unsigned>(sample->door_id) << ", is_open="
                            << (sample->is_open ? "true" : "false") << "}";
                    },
                    /*max_num_samples=*/1);
            });
            raw->DoorEvent_.Subscribe(/*max_sample_count=*/5);
            std::cout << "[door_sub] Subscribed to app_b/DoorStatus::DoorEvent" << std::endl;
        },
        specifier_result.value());

    if (!find_result.has_value()) {
        score::mw::log::LogError() << "[door_sub] StartFindService failed: "
                                   << find_result.error().Message();
        return EXIT_FAILURE;
    }

    while (!g_shutdown_requested.load(std::memory_order_acquire)) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }

    std::cout << "[door_sub] Shutting down." << std::endl;
    return EXIT_SUCCESS;
}
