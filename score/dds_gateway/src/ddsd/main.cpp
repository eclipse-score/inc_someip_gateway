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
#include "score/dds_gateway/include/ddsd/dds/factory/DdsStackFactory.h"
#include "score/dds_gateway/include/configparser/ConfigParser.h"
#include "score/dds_gateway/include/ddsd/DdsdRuntime.h"
#include "score/dds_gateway/include/types/TypeRegistryBuilder.h"

#include <atomic>
#include <chrono>
#include <csignal>
#include <fstream>
#include <filesystem>
#include <iostream>
#include <memory>
#include <sstream>
#include <thread>

#include <score/json/json_parser.h>
#include <score/mw/log/logging.h>
#include "score/mw/com/runtime.h"
#include <score/span.hpp>

static std::atomic<bool> g_shutdown_request{false};

/**
 * @brief Signal handler initiating graceful termination.
 *
 * @param signum Captured signal number (e.g. SIGINT or SIGTERM).
 */
void signal_handler(int signum) {
    if (signum == SIGINT || signum == SIGTERM) {
        score::mw::log::LogInfo() << "\n[ddsd] Shutdown signal (" << signum
                                   << ") received. Initiating graceful shutdown...";
        g_shutdown_request.store(true, std::memory_order_release);
    }
}

/**
 * @brief The main execution loop of the ddsd daemon.
 *
 * @param argc Argument count.
 * @param argv Argument vector values.
 * @return Exit status (EXIT_SUCCESS / EXIT_FAILURE).
 */
int main(int argc, char* argv[]) {
    score::cpp::span<char*> args(argv, argc);

    if (argc != 2) {
        score::mw::log::LogError() << "Usage: " << std::string{args[0]}
                                    << " <path/to/gw_config.json>";
        return EXIT_FAILURE;
    }
    const std::string gw_config_path = args[1];

    signal(SIGINT, signal_handler);
    signal(SIGTERM, signal_handler);

    score::mw::log::LogInfo() << "[ddsd] Loading Gateway configuration from: " << gw_config_path;
    std::ifstream file(gw_config_path);
    if (!file.is_open()) {
        score::mw::log::LogError() << "[ddsd] Error: Cannot open config file: " << gw_config_path;
        return EXIT_FAILURE;
    }
    std::stringstream buffer;
    buffer << file.rdbuf();
    std::string json_content = buffer.str();

    score::json::JsonParser json_parser;
    auto parse_result = json_parser.FromBuffer(json_content);
    if (!parse_result.has_value()) {
        score::mw::log::LogError() << "[ddsd] Gateway configuration parsing failed: "
                                    << parse_result.error().Message();
        return EXIT_FAILURE;
    }
    auto json_root = std::move(parse_result).value();

    dds_gateway::config::ConfigParser parser;
    auto config_result = parser.Parse(json_root);
    if (!config_result.has_value()) {
        const auto& err = config_result.error();
        if (!err.UserMessage().empty()) {
            score::mw::log::LogError() << "[ddsd] Error: Failed to parse DDS Gateway configuration: "
                                       << err.Message() << " (" << err.UserMessage() << ")";
        } else {
            score::mw::log::LogError() << "[ddsd] Error: Failed to parse DDS Gateway configuration: "
                                       << err.Message();
        }
        return EXIT_FAILURE;
    }

    auto parsed_config = std::move(config_result.value().config);
    auto capacity = config_result.value().capacity;

    // DDSD uses mw::com only for SOCom IPC, not application deployment.
    // Keep the original CLI: locate the dedicated manifest beside the route JSON.
    const auto ipc_manifest = std::filesystem::path{gw_config_path}.parent_path() /
                              "mw_com_config_ddsd_ipc.json";
    std::ifstream ipc_file{ipc_manifest};
    if (!ipc_file.is_open())
    {
        score::mw::log::LogError() << "[ddsd] Missing SOCom IPC manifest: "
                                   << ipc_manifest.string();
        return EXIT_FAILURE;
    }
    ipc_file.close();
    score::mw::com::runtime::InitializeRuntime(
        score::mw::com::runtime::RuntimeConfiguration{
            score::filesystem::Path{ipc_manifest.string()}});
    
    auto dds_stack = dds::create_dds_stack();
    if (!dds_stack) {
        score::mw::log::LogError()
            << "[ddsd] create_dds_stack() returned nullptr -- no DDS stack adapter was linked in "
               "(check that the adapter's registrar .cpp is built with alwayslink = True)";
        return EXIT_FAILURE;
    }

    auto runtime_result = dds_gateway::ddsd::DdsdRuntime::Create(
        parsed_config, std::move(dds_stack), capacity);
    if (!runtime_result.has_value()) {
        score::mw::log::LogError() << "[ddsd] Failed to create DdsdRuntime: "
                                   << runtime_result.error().Message();
        return EXIT_FAILURE;
    }

    auto runtime = std::move(runtime_result).value();

    auto start_result = runtime->Start();
    if (!start_result.has_value()) {
        score::mw::log::LogError() << "[ddsd] Failed to start DdsdRuntime: "
                                   << start_result.error().Message();
        return EXIT_FAILURE;
    }

    score::mw::log::LogInfo() << "[ddsd] Started, waiting for shutdown signal...";

    while (!g_shutdown_request.load(std::memory_order_acquire)) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }

    score::mw::log::LogInfo() << "[ddsd] Shutting down...";
    auto stop_result = runtime->StopAndDrain();
    if (!stop_result.has_value()) {
        score::mw::log::LogError() << "[ddsd] Error during runtime StopAndDrain: "
                                   << stop_result.error().Message();
    }

    score::mw::log::LogInfo() << "[ddsd] Terminated gracefully.";
    return EXIT_SUCCESS;
}
