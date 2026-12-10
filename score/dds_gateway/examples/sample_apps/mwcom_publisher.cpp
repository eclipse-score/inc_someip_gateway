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
 * app_a/src/main.cpp
 *
 * Sample publisher ("APP A" from the send-path diagram). Offers
 * "app_a/DoorStatus" as a GenericSkeleton with one event, "DoorEvent", and
 * publishes a new DoorStatus sample once a second. gatewayd's MwToDdsService
 * discovers this instance via GenericProxy, subscribes to DoorEvent, and
 * bridges each sample out to DDS (per gw_config.json's mwcomToDdsRoutes entry).
 *
 * Uses GenericSkeleton (not a typed Skeleton<T>) deliberately: the DDS
 * gateway's whole design treats app-facing types as dynamic/config-driven
 * (see IDataType/DynamicType), so this app mirrors that by describing
 * DoorStatus's layout via DataTypeMetaInfo instead of codegen -- exactly the
 * same mechanism dds_to_mw_service.cpp uses to build its own GenericSkeletons.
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
#include <vector>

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
    score::mw::log::LogInfo() << "[app_a] LoLa runtime initialized with manifest: " << mw_com_config_path;

    // --- 1. TYPED SKELETON FOR DOOR STATUS ---
    using DoorSkeleton = score::mw::com::AsSkeleton<com::example::DoorServiceInterface>;
    auto door_spec_res = score::mw::com::InstanceSpecifier::Create(std::string("app_a/DoorStatus"));
    auto door_skel_res = DoorSkeleton::Create(door_spec_res.value());
    auto door_skeleton = std::move(door_skel_res).value();
    door_skeleton.OfferService();
    score::mw::log::LogInfo() << "[app_a] Offering app_a/DoorStatus";

    // --- 2. TYPED SKELETON FOR WINDOW STATUS ---
    using WindowSkeleton = score::mw::com::AsSkeleton<com::example::WindowServiceInterface>;
    auto window_spec_res = score::mw::com::InstanceSpecifier::Create(std::string("app_a/WindowService"));
    auto window_skel_res = WindowSkeleton::Create(window_spec_res.value());
    auto window_skeleton = std::move(window_skel_res).value();
    window_skeleton.OfferService();
    score::mw::log::LogInfo() << "[app_a] Offering app_a/WindowService";

    std::uint8_t door_id = 16;
    bool is_open = false;

    while (!g_shutdown_requested.load(std::memory_order_acquire)) {
        // Publish DoorEvent
        auto maybe_sample = door_skeleton.DoorEvent_.Allocate();
        if (!maybe_sample.has_value()) {
            score::mw::log::LogError() << "[app_a] Allocate failed: " << maybe_sample.error().Message();
        } else {
            auto sample = std::move(maybe_sample).value();
            sample->door_id = door_id;
            sample->is_open = is_open;

            auto send_result = door_skeleton.DoorEvent_.Send(std::move(sample));
            if (!send_result.has_value()) {
                score::mw::log::LogError() << "[app_a] Send failed: " << send_result.error().Message();
            } else {
                std::cout << "[app_a] Published DoorStatus{door_id=" << static_cast<int>(door_id)
                          << ", is_open=" << (is_open ? "true" : "false") << "}" << std::endl;
            }
        }

        // Publish WindowEvent
        auto maybe_window_sample = window_skeleton.WindowEvent_.Allocate();
        if (!maybe_window_sample.has_value()) {
            score::mw::log::LogError() << "[app_a] Window Allocate failed: " << maybe_window_sample.error().Message();
        } else {
            auto window_sample = std::move(maybe_window_sample).value();
            
            std::uint8_t w_id = door_id + 10;
            bool w_is_open = !is_open;
            window_sample->window_id = w_id;
            window_sample->is_open = w_is_open;

            auto send_result = window_skeleton.WindowEvent_.Send(std::move(window_sample));
            if (!send_result.has_value()) {
                score::mw::log::LogError() << "[app_a] Window Send failed: " << send_result.error().Message();
            } else {
                std::cout << "[app_a] Published WindowStatus{window_id=" << static_cast<int>(w_id)
                          << ", is_open=" << (w_is_open ? "true" : "false") << "}" << std::endl;
            }
        }

        is_open = !is_open;
        std::this_thread::sleep_for(std::chrono::seconds(1));
    }

    std::cout << "[app_a] Shutting down." << std::endl;
    return EXIT_SUCCESS;
}