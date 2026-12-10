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
 * Offers ONLY app_a/WindowService (service 101). Split out of mwcom_publisher so
 * that a single service can be crashed independently: killing this process must
 * take service 101 UNAVAILABLE while service 100 keeps flowing. That per-service
 * isolation is what LocalServiceStateManager + SocomStatePublisher exist to
 * guarantee, and it cannot be tested from a process that offers both.
 */
#include <array>
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdlib>
#include <iostream>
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
    score::mw::log::LogInfo() << "[window_pub] LoLa runtime initialized";

    using WindowSkeleton = score::mw::com::AsSkeleton<com::example::WindowServiceInterface>;
    auto spec_res = score::mw::com::InstanceSpecifier::Create(std::string("app_a/WindowService"));
    if (!spec_res.has_value()) {
        score::mw::log::LogError() << "[window_pub] InstanceSpecifier::Create failed: "
                                   << spec_res.error().Message();
        return EXIT_FAILURE;
    }
    auto skel_res = WindowSkeleton::Create(spec_res.value());
    if (!skel_res.has_value()) {
        score::mw::log::LogError() << "[window_pub] Skeleton::Create failed: "
                                   << skel_res.error().Message();
        return EXIT_FAILURE;
    }
    auto skeleton = std::move(skel_res).value();
    // OfferService() is [[nodiscard]]. Swallowing it would let this process sit
    // in its publish loop having never offered anything, which looks identical
    // to a transport fault from the far side.
    const auto offer_result = skeleton.OfferService();
    if (!offer_result.has_value()) {
        score::mw::log::LogError() << "[window_pub] OfferService failed: "
                                   << offer_result.error().Message();
        return EXIT_FAILURE;
    }
    score::mw::log::LogInfo() << "[window_pub] Offering app_a/WindowService (service 101)";

    std::uint8_t window_id = 0;  // monotonic seq: replay/freeze detector
    bool is_open = false;

    while (!g_shutdown_requested.load(std::memory_order_acquire)) {
        auto maybe_sample = skeleton.WindowEvent_.Allocate();
        if (!maybe_sample.has_value()) {
            score::mw::log::LogError() << "[window_pub] Allocate failed: "
                                       << maybe_sample.error().Message();
        } else {
            auto sample = std::move(maybe_sample).value();
            sample->window_id = window_id;
            sample->is_open = is_open;
            auto send_result = skeleton.WindowEvent_.Send(std::move(sample));
            if (!send_result.has_value()) {
                score::mw::log::LogError() << "[window_pub] Send failed: "
                                           << send_result.error().Message();
            } else {
                std::cout << "[window_pub] Published WindowStatus{window_id="
                          << static_cast<int>(window_id) << ", is_open="
                          << (is_open ? "true" : "false") << "}" << std::endl;
            }
        }
        is_open = !is_open;
        ++window_id;   // strictly increasing: live data cannot repeat or go backwards
        std::this_thread::sleep_for(std::chrono::seconds(1));
    }

    std::cout << "[window_pub] Shutting down." << std::endl;
    return EXIT_SUCCESS;
}
