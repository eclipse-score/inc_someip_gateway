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
/********************************************************************************
 * app_b/src/main.cpp
 *
 * Sample receiver ("APP B" from the receive-path diagram). Discovers
 * "app_b/DoorStatus" as a GenericProxy with one event, "DoorEvent", and
 * prints every sample it receives. gatewayd's DdsToMwService offers this
 * instance as a GenericSkeleton, fed by ddsd's DdsSubscribeService, fed by
 * whatever real DDS publisher (e.g. dds_publisher_app) is writing to the
 * corresponding topic.
 *
 * Mirrors app_a/src/main.cpp's structure, reversed: App A is a
 * GenericSkeleton (provider); App B is a GenericProxy (consumer). Uses
 * GenericProxy (not a typed Proxy<T>) for the same reason app_a uses
 * GenericSkeleton -- the gateway's whole design treats app-facing types as
 * dynamic/config-driven.
 ********************************************************************************/
#include <array>
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>
#include <thread>

#include "score/mw/com/runtime.h"
#include "score/mw/com/types.h"
#include "score/mw/log/logging.h"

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
    score::mw::log::LogInfo() << "[app_b] LoLa runtime initialized with manifest: " << mw_com_config_path;

    auto specifier_result = score::mw::com::InstanceSpecifier::Create(std::string("app_b/DoorStatus"));
    if (!specifier_result.has_value()) {
        score::mw::log::LogError() << "[app_b] InstanceSpecifier::Create failed: "
                                    << specifier_result.error().Message();
        return EXIT_FAILURE;
    }

    score::mw::log::LogInfo() << "[app_b] Looking for app_b/DoorStatus...";
    using DoorServiceProxy = score::mw::com::AsProxy<com::example::DoorServiceInterface>;

    // StartFindService is async -- everything from here on happens inside
    // the callback once gatewayd's skeleton is discovered.
    auto find_result = DoorServiceProxy::StartFindService(
        [](auto handles, auto find_handle) {
            auto proxy_result = DoorServiceProxy::Create(handles.front());
            if (!proxy_result.has_value()) {
                score::mw::log::LogError() << "[app_b] Proxy::Create failed: "
                                            << proxy_result.error().Message();
                return;
            }

            auto* proxy = new DoorServiceProxy(std::move(proxy_result).value());

            proxy->DoorEvent_.SetReceiveHandler([proxy]() {
                proxy->DoorEvent_.GetNewSamples(
                    [](score::mw::com::SamplePtr<com::example::DoorStatus> sample) {
                        score::mw::log::LogInfo() << "[app_b] Received DoorStatus{door_id="
                                  << static_cast<unsigned>(sample->door_id)
                                  << ", is_open=" << (sample->is_open ? "true" : "false") << "}" ;
                    },
                    /*max_num_samples=*/1);
            });

            proxy->DoorEvent_.Subscribe(/*max_sample_count=*/5);
            std::cout << "[app_b] Subscribed to app_b/DoorStatus::DoorEvent" << std::endl;

            DoorServiceProxy::StopFindService(find_handle);
        },
        specifier_result.value());

    if (!find_result.has_value()) {
        score::mw::log::LogError() << "[app_b] StartFindService failed: " << find_result.error().Message();
        return EXIT_FAILURE;
    }

    auto window_specifier_result = score::mw::com::InstanceSpecifier::Create(std::string("app_b/WindowService"));
    if (!window_specifier_result.has_value()) {
        score::mw::log::LogError() << "[app_b] InstanceSpecifier::Create failed: "
                                    << window_specifier_result.error().Message();
        return EXIT_FAILURE;
    }

    score::mw::log::LogInfo() << "[app_b] Looking for app_b/WindowService...";
    using WindowServiceProxy = score::mw::com::AsProxy<com::example::WindowServiceInterface>;

    auto window_find_result = WindowServiceProxy::StartFindService(
        [](auto handles, auto find_handle) {
            auto proxy_result = WindowServiceProxy::Create(handles.front());
            if (!proxy_result.has_value()) {
                score::mw::log::LogError() << "[app_b] Proxy::Create failed: "
                                            << proxy_result.error().Message();
                return;
            }

            auto* proxy = new WindowServiceProxy(std::move(proxy_result).value());

            proxy->WindowEvent_.SetReceiveHandler([proxy]() {
                proxy->WindowEvent_.GetNewSamples(
                    [](score::mw::com::SamplePtr<com::example::WindowStatus> sample) {
                        score::mw::log::LogInfo() << "[app_b] Received WindowStatus{window_id="
                                  << static_cast<unsigned>(sample->window_id)
                                  << ", is_open=" << (sample->is_open ? "true" : "false") << "}" ;
                    },
                    /*max_num_samples=*/1);
            });

            proxy->WindowEvent_.Subscribe(/*max_sample_count=*/5);
            std::cout << "[app_b] Subscribed to app_b/WindowService::WindowEvent" << std::endl;

            WindowServiceProxy::StopFindService(find_handle);
        },
        window_specifier_result.value());

    if (!window_find_result.has_value()) {
        score::mw::log::LogError() << "[app_b] StartFindService failed: " << window_find_result.error().Message();
        return EXIT_FAILURE;
    }

    while (!g_shutdown_requested.load(std::memory_order_acquire)) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }

    std::cout << "[app_b] Shutting down." << std::endl;
    return EXIT_SUCCESS;
}
