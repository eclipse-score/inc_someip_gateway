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
#include "score/dds_gateway/include/configparser/ConfigParser.h"
#include "score/dds_gateway/include/types/TypeRegistryBuilder.h"
#include "score/dds_gateway/include/types/TypeRegistry.h"
#include "score/dds_gateway/include/gatewayd/GatewayRuntime.h"
#include "score/json/json_parser.h"
#include "score/mw/com/runtime.h"
#include "score/mw/log/logging.h"
#include "score/os/unistd.h"

#include <csignal>
#include <cstdlib>
#include <exception>
#include <fstream>
#include <pthread.h>
#include <string>
#include <string_view>

int main(int argc, char* argv[]) {
    try {
        if (argc < 2) {
            score::mw::log::LogError() << "Usage: " << std::string_view{argv[0]}
                                       << " <path/to/dds_gateway_config.json> [<path/to/mw_com_config.json>]";
            return EXIT_FAILURE;
        }

        // A write to the socket of a ddsd that has just stopped must not kill gatewayd: with
        // SIGPIPE ignored, the write returns an error (EPIPE) and the link-down path takes over.
        // Before any thread is created, so every thread inherits it.
        std::signal(SIGPIPE, SIG_IGN);

        // The thread that runs startup, StartFindService() and shutdown: a discovery callback
        // on this thread was called synchronously from StartFindService().
        score::mw::log::LogDebug() << "[gatewayd] main thread: tid=" << score::os::Unistd::Default()->gettid();

        // mw::com reads its service manifest on first use. Without an explicit path it
        // reads ./etc/mw_com_config.json (relative to the working directory) and
        // terminates the process if that file is missing. Must run before any mw::com use.
        if (argc >= 3) {
            const std::string_view mw_com_config_path{argv[2]};
            score::mw::com::runtime::InitializeRuntime(score::mw::com::runtime::RuntimeConfiguration{
                score::filesystem::Path{std::string{mw_com_config_path}}});
            score::mw::log::LogInfo() << "[gatewayd] mw::com runtime initialized with manifest: "
                                      << mw_com_config_path;
        }

        const std::string_view gw_config_path{argv[1]};
        score::mw::log::LogInfo() << "[gatewayd] Loading Gateway configuration from: " << gw_config_path;

        // Efficient single-allocation file reading
        std::ifstream file(argv[1], std::ios::binary | std::ios::ate);
        if (!file.is_open()) {
            score::mw::log::LogError() << "[gatewayd] Error: Cannot open config file: " << gw_config_path;
            return EXIT_FAILURE;
        }

        const auto file_size = file.tellg();
        file.seekg(0, std::ios::beg);
        std::string json_content(static_cast<std::size_t>(file_size), '\0');
        if (!file.read(json_content.data(), file_size)) {
            score::mw::log::LogError() << "[gatewayd] Error: Failed to read config file: " << gw_config_path;
            return EXIT_FAILURE;
        }

        score::json::JsonParser json_parser;
        auto parse_result = json_parser.FromBuffer(json_content);
        if (!parse_result.has_value()) {
            score::mw::log::LogError() << "[gatewayd] Error: Failed to parse JSON buffer: "
                                       << parse_result.error().Message();
            return EXIT_FAILURE;
        }

        auto json_root = std::move(parse_result).value();

        auto log_error_with_user_msg = [](std::string_view stage, const auto& err) {
            if (!err.UserMessage().empty()) {
                score::mw::log::LogError() << "[gatewayd] Error: " << stage << ": "
                                           << err.Message() << " (" << err.UserMessage() << ")";
            } else {
                score::mw::log::LogError() << "[gatewayd] Error: " << stage << ": "
                                           << err.Message();
            }
        };

        dds_gateway::config::ConfigParser parser;
        auto config_result = parser.Parse(json_root);
        if (!config_result.has_value()) {
            log_error_with_user_msg("Failed to parse DDS Gateway configuration", config_result.error());
            return EXIT_FAILURE;
        }

        auto parsed_config = std::move(config_result.value().config);
        auto capacity = config_result.value().capacity;

        score::mw::log::LogInfo() << "[gatewayd] Successfully parsed configuration: "
                                  << parsed_config.local_services.size() << " local and "
                                  << parsed_config.remote_services.size() << " remote services (Provider "
                                  << parsed_config.local_provider_id << ").";

        for (const auto& svc : parsed_config.local_services) {
            score::mw::log::LogDebug() << "  - Local Service: " << svc.key.service_id << "/" << svc.key.instance_id
                                       << " (" << svc.instance_specifier << ") [" << svc.events.size() << " events]";
        }
        for (const auto& svc : parsed_config.remote_services) {
            score::mw::log::LogDebug() << "  - Remote Service: " << svc.key.service_id << "/" << svc.key.instance_id
                                       << " (" << svc.instance_specifier << ") [" << svc.events.size() << " events]";
        }

        // Build TypeRegistry and calculate aggregate memory capacities
        auto type_registry_res = dds_gateway::dds::BuildTypeRegistry(parsed_config, capacity);
        if (!type_registry_res.has_value()) {
            log_error_with_user_msg("Failed to build TypeRegistry", type_registry_res.error());
            return EXIT_FAILURE;
        }
        auto type_registry = std::move(type_registry_res).value();

        score::mw::log::LogInfo() << "[gatewayd] Successfully built TypeRegistry: "
                                  << type_registry.Size() << " datatypes compiled.";

        // Block SIGINT and SIGTERM on the main thread for synchronous handling via sigwait
        sigset_t sig_set;
        sigemptyset(&sig_set);
        sigaddset(&sig_set, SIGINT);
        sigaddset(&sig_set, SIGTERM);
        pthread_sigmask(SIG_BLOCK, &sig_set, nullptr);

        // Create GatewayRuntime
        auto runtime_res = dds_gateway::GatewayRuntime::Create(
            std::move(parsed_config),
            std::move(type_registry),
            capacity);
        if (!runtime_res.has_value()) {
            score::mw::log::LogError() << "[gatewayd] Failed to create GatewayRuntime: "
                                       << runtime_res.error().Message();
            return EXIT_FAILURE;
        }
        auto runtime = std::move(runtime_res).value();

        // Start GatewayRuntime
        auto start_res = runtime->Start();
        if (!start_res.has_value()) {
            score::mw::log::LogError() << "[gatewayd] Failed to start GatewayRuntime: "
                                       << start_res.error().Message();
            return EXIT_FAILURE;
        }

        score::mw::log::LogInfo() << "[gatewayd] Gateway daemon running. Waiting for shutdown signal...";

        // Wait synchronously for termination signal
        int sig = 0;
        const int sigwait_res = sigwait(&sig_set, &sig);
        if (sigwait_res != 0) {
            score::mw::log::LogError() << "[gatewayd] sigwait failed with code: " << sigwait_res;
            runtime->Shutdown();
            return EXIT_FAILURE;
        }

        score::mw::log::LogInfo() << "[gatewayd] Received signal " << sig << ", initiating graceful shutdown...";
        runtime->Shutdown();
        score::mw::log::LogInfo() << "[gatewayd] Gateway daemon successfully stopped. Exiting cleanly.";

        return EXIT_SUCCESS;
    } catch (const std::exception& ex) {
        score::mw::log::LogFatal() << "[gatewayd] Fatal unhandled exception in main: " << std::string_view{ex.what()};
        return EXIT_FAILURE;
    } catch (...) {
        score::mw::log::LogFatal() << "[gatewayd] Fatal unhandled unknown exception in main";
        return EXIT_FAILURE;
    }
}
