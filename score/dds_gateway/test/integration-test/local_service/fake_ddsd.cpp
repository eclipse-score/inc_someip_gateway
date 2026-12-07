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
// Fake ddsd for the integration tests: the real SocomTransport in the ddsd role, with the same
// gateway configuration as gatewayd, but without DDS. It prints what reaches it from gatewayd:
//
//   [fake_ddsd] link up / link down
//   [fake_ddsd] service 20001_200_1 available / not available
//   [fake_ddsd] data 20001_200_1 event 2, 32 bytes: 00010000020000004433...
//
//   fake_ddsd <path/to/gateway_config.json>
//
// Everything between the two processes is real (sockets, shared memory, binding, transport), so
// gatewayd cannot tell it from a ddsd. It does not test ddsd's own logic (DDS writers, topics).

#include "score/dds_gateway/include/configparser/ConfigParser.h"
#include "score/dds_gateway/include/network/SocomTransport.h"
#include "score/dds_gateway/include/types/TypeRegistryBuilder.h"

#include "score/json/json_parser.h"
#include "score/mw/log/logging.h"

#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <pthread.h>
#include <sstream>
#include <string>

namespace {

using dds_gateway::network::SocomTransport;
namespace gw = dds_gateway::service;  // the gateway's id types (ProviderId, ServiceKey, ByteView)

std::string ServiceName(gw::ProviderId provider, gw::ServiceKey key)
{
    return std::to_string(provider) + "_" + std::to_string(key.service_id) + "_" + std::to_string(key.instance_id);
}

/// The bytes as one block of hex digits, like mw::log prints a LogRawBuffer.
std::string Hex(gw::ByteView bytes)
{
    std::string text;
    text.reserve(bytes.size * 2U);
    char pair[3]{};
    for (std::size_t index = 0U; index < bytes.size; ++index)
    {
        std::snprintf(pair, sizeof(pair), "%02x", bytes.data[index]);
        text += pair;
    }
    return text;
}

}  // namespace

int main(int argc, char* argv[])
{
    if (argc != 2)
    {
        std::cerr << "Usage: " << argv[0] << " <path/to/gateway_config.json>\n";
        return EXIT_FAILURE;
    }

    // Before any thread exists: SIGINT/SIGTERM only through sigwait() below, and a write to the
    // socket of a dead gatewayd must not kill this process (it becomes an error code).
    sigset_t stop_signals;
    sigemptyset(&stop_signals);
    sigaddset(&stop_signals, SIGINT);
    sigaddset(&stop_signals, SIGTERM);
    pthread_sigmask(SIG_BLOCK, &stop_signals, nullptr);
    std::signal(SIGPIPE, SIG_IGN);

    // The same configuration file and the same steps as gatewayd's main(): parse, compile types.
    std::ifstream file(argv[1]);
    if (!file.is_open())
    {
        std::cerr << "[fake_ddsd] cannot open " << argv[1] << "\n";
        return EXIT_FAILURE;
    }
    std::stringstream content;
    content << file.rdbuf();
    score::json::JsonParser json_parser;
    auto json = json_parser.FromBuffer(content.str());
    if (!json.has_value())
    {
        std::cerr << "[fake_ddsd] invalid JSON in " << argv[1] << "\n";
        return EXIT_FAILURE;
    }
    auto json_root = std::move(json).value();
    dds_gateway::config::ConfigParser parser;
    auto parsed = parser.Parse(json_root);
    if (!parsed.has_value())
    {
        std::cerr << "[fake_ddsd] configuration rejected: " << parsed.error().Message() << "\n";
        return EXIT_FAILURE;
    }
    auto config = std::move(parsed.value().config);
    auto capacity = parsed.value().capacity;
    auto types = dds_gateway::dds::BuildTypeRegistry(config, capacity);
    if (!types.has_value())
    {
        std::cerr << "[fake_ddsd] type registry failed: " << types.error().Message() << "\n";
        return EXIT_FAILURE;
    }

    // The real transport, in the ddsd role: it builds the same table, so the same names as gatewayd.
    auto created = SocomTransport::Create(dds_gateway::network::TransportRole::kDdsd, config.transport);
    if (!created.has_value())
    {
        std::cerr << "[fake_ddsd] SocomTransport::Create failed: " << created.error().Message() << "\n";
        return EXIT_FAILURE;
    }
    auto transport = std::move(created).value();
    const auto prepared = transport->PrepareStorage(config, types.value(), capacity);
    if (!prepared.has_value())
    {
        std::cerr << "[fake_ddsd] PrepareStorage failed: " << prepared.error().Message() << "\n";
        return EXIT_FAILURE;
    }

    // The handlers run on the binding's threads; the data handler must be fast (the binding holds
    // its lock), so it only prints.
    transport->SetLinkUpHandler([]() { std::cout << "[fake_ddsd] link up" << std::endl; });
    transport->SetLinkDownHandler([]() { std::cout << "[fake_ddsd] link down" << std::endl; });
    transport->SetAvailabilityHandler([](gw::ProviderId provider, gw::ServiceKey key, bool available) {
        std::cout << "[fake_ddsd] service " << ServiceName(provider, key)
                  << (available ? " available" : " not available") << std::endl;
    });
    transport->SetDataHandler(
        [](gw::ProviderId provider, gw::ServiceKey key, gw::EventId event, gw::ByteView cdr) {
            std::cout << "[fake_ddsd] data " << ServiceName(provider, key) << " event " << event << ", " << cdr.size
                      << " bytes: " << Hex(cdr) << std::endl;
        });

    const auto started = transport->Start();
    if (!started.has_value())
    {
        std::cerr << "[fake_ddsd] Start failed: " << started.error().Message() << "\n";
        return EXIT_FAILURE;
    }
    std::cout << "[fake_ddsd] started on channel " << config.transport.channel_name << std::endl;

    int signal_number{0};
    sigwait(&stop_signals, &signal_number);

    transport->StopAndDrain();
    std::cout << "[fake_ddsd] stopped" << std::endl;
    return EXIT_SUCCESS;
}
