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
 * dds_publisher_app/main.cpp
 *
 * Standalone verification tool: publishes DoorStatus{door_id, is_open}
 * directly onto a DDS topic using raw CycloneDDS C API, feeding ddsd's
 * receive path (ddsToMwcomRoutes). Mirrors dds_test_subscriber's structure
 * exactly, just as a writer instead of a reader -- no dependency on the
 * gateway's abstraction layers, since it's meant to simulate an external DDS
 * participant (e.g. another ECU's real DDS application), not be part of the
 * gateway.
 *
 * ddsd will independently build a *reader* on this same topic (via
 * CycloneDdsTopic::build_dynamic_type, driven by gw_config.json's
 * ddsToMwcomRoutes entry) -- for the two to match at discovery, this tool's
 * dynamic type must be structurally compatible, hence the same hardcoded
 * {door_id: uint8, is_open: bool} construction used in dds_test_subscriber.
 *
 * QoS: BEST_EFFORT, matching the choice already proven to work in
 * dds_test_subscriber (ddsd's writer -> that tool's BEST_EFFORT reader
 * matched successfully) -- ddsd's own reader currently ignores
 * DataReaderConfig (TODO in CycloneDdsSubscriber::create_datareader) and
 * uses Cyclone's defaults, so if this doesn't match at discovery, that TODO
 * is the first place to look.
 *
 * Usage: dds_publisher_app [domain_id] [topic_name]
 *   defaults: domain_id=0, topic_name="vehicle/door_status_from_dds"
 ********************************************************************************/
extern "C" {
#include "dds/dds.h"
#include "dds/ddsi/ddsi_serdata.h"
#include "dds/ddsi/ddsi_sertype.h"
}

#include <array>
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>
#include <string>

namespace {
std::atomic<bool> g_shutdown{false};

void signal_handler(int signum) {
    if (signum == SIGINT || signum == SIGTERM) {
        g_shutdown.store(true, std::memory_order_release);
    }
}
}  // namespace

int main(int argc, char** argv) {
    int32_t domain_id = 0;
    const char* topic_name = "vehicle/door_status_from_dds";
    if (argc > 1) {
        domain_id = static_cast<int32_t>(std::atoi(argv[1]));
    }
    if (argc > 2) {
        topic_name = argv[2];
    }

    bool is_window = (std::string(topic_name).find("window") != std::string::npos);
    const char* type_name = is_window ? "WindowStatus" : "DoorStatus";
    const char* id_field_name = is_window ? "window_id" : "door_id";

    std::signal(SIGINT, signal_handler);
    std::signal(SIGTERM, signal_handler);

    dds_entity_t participant = dds_create_participant(domain_id, nullptr, nullptr);
    if (participant < 0) {
        std::fprintf(stderr, "dds_create_participant failed: %s\n", dds_strretcode(-participant));
        return EXIT_FAILURE;
    }

    // Build a dynamic type matching the expected struct based on the topic.
    dds_dynamic_type_t struct_type = dds_dynamic_type_create(
        participant, dds_dynamic_type_descriptor_t{.kind = DDS_DYNAMIC_STRUCTURE, .name = type_name});
    if (struct_type.ret != DDS_RETCODE_OK) {
        std::fprintf(stderr, "dds_dynamic_type_create failed: %s\n", dds_strretcode(-struct_type.ret));
        return EXIT_FAILURE;
    }

    dds_return_t rc = dds_dynamic_type_set_autoid(&struct_type, DDS_DYNAMIC_TYPE_AUTOID_SEQUENTIAL);
    if (rc != DDS_RETCODE_OK) {
        std::fprintf(stderr, "dds_dynamic_type_set_autoid failed: %s\n", dds_strretcode(-rc));
        dds_dynamic_type_unref(&struct_type);
        return EXIT_FAILURE;
    }

    rc = dds_dynamic_type_add_member(&struct_type, DDS_DYNAMIC_MEMBER_PRIM(DDS_DYNAMIC_UINT8, id_field_name));
    if (rc < 0) {
        std::fprintf(stderr, "Failed to add member '%s': %s\n", id_field_name, dds_strretcode(-rc));
        dds_dynamic_type_unref(&struct_type);
        return EXIT_FAILURE;
    }
    rc = dds_dynamic_type_add_member(&struct_type, DDS_DYNAMIC_MEMBER_PRIM(DDS_DYNAMIC_BOOLEAN, "is_open"));
    if (rc < 0) {
        std::fprintf(stderr, "Failed to add member 'is_open': %s\n", dds_strretcode(-rc));
        dds_dynamic_type_unref(&struct_type);
        return EXIT_FAILURE;
    }

    dds_typeinfo_t* type_info = nullptr;
    rc = dds_dynamic_type_register(&struct_type, &type_info);
    if (rc != DDS_RETCODE_OK) {
        std::fprintf(stderr, "dds_dynamic_type_register failed: %s\n", dds_strretcode(-rc));
        return EXIT_FAILURE;
    }

    dds_topic_descriptor_t* descriptor = nullptr;
    rc = dds_create_topic_descriptor(DDS_FIND_SCOPE_LOCAL_DOMAIN, participant, type_info, 0, &descriptor);
    dds_free_typeinfo(type_info);
    if (rc != DDS_RETCODE_OK) {
        std::fprintf(stderr, "dds_create_topic_descriptor failed: %s\n", dds_strretcode(-rc));
        return EXIT_FAILURE;
    }

    dds_entity_t topic = dds_create_topic(participant, descriptor, topic_name, nullptr, nullptr);
    dds_delete_topic_descriptor(descriptor);
    if (topic < 0) {
        std::fprintf(stderr, "dds_create_topic failed for '%s': %s\n", topic_name, dds_strretcode(-topic));
        return EXIT_FAILURE;
    }

    // BEST_EFFORT -- same choice already proven to work in dds_test_subscriber.
    dds_qos_t* qos = dds_create_qos();
    dds_qset_reliability(qos, DDS_RELIABILITY_BEST_EFFORT, DDS_SECS(0));
    dds_entity_t writer = dds_create_writer(participant, topic, qos, nullptr);
    dds_delete_qos(qos);
    if (writer < 0) {
        std::fprintf(stderr, "dds_create_writer failed: %s\n", dds_strretcode(-writer));
        return EXIT_FAILURE;
    }

    // Fetch this writer's sertype, needed to build a raw ddsi_serdata --
    // same first step as CycloneDdsDataWriter::write_cdr.
    const struct ddsi_sertype* sertype = nullptr;
    if (dds_get_entity_sertype(writer, &sertype) < 0) {
        std::fprintf(stderr, "Failed to get sertype from writer\n");
        return EXIT_FAILURE;
    }

    std::printf("Publishing on domain %d, topic '%s'...\n", domain_id, topic_name);

    std::uint8_t id_val = 42;
    bool is_open = false;

    while (!g_shutdown.load(std::memory_order_acquire)) {
        // Hand-built CDR payload: 4-byte little-endian encapsulation header
        // (0x00 0x01 0x00 0x00), then id (uint8) and is_open (bool, 1
        // byte) with no padding between them -- exactly what
        // DynamicSerializer::serialize produces for this type on the
        // gatewayd side, so ddsd's reader decodes it identically regardless
        // of which side produced it.
        std::array<std::uint8_t, 6> payload = {0x00, 0x01, 0x00, 0x00, id_val,
                                                static_cast<std::uint8_t>(is_open ? 1 : 0)};

        ddsrt_iovec_t iov = {.iov_base = payload.data(), .iov_len = payload.size()};
        struct ddsi_serdata* serdata = ddsi_serdata_from_ser_iov(sertype, SDK_DATA, 1, &iov, payload.size());
        if (serdata == nullptr) {
            std::fprintf(stderr, "Failed to create ddsi_serdata wrapper\n");
        } else {
            dds_return_t status = dds_writecdr(writer, serdata);
            if (status != DDS_RETCODE_OK) {
                std::fprintf(stderr, "dds_writecdr failed: %s\n", dds_strretcode(-status));
            } else {
                std::printf("Published %s{%s=%u, is_open=%s}\n", type_name, id_field_name, static_cast<unsigned>(id_val),
                            is_open ? "true" : "false");
            }
        }

        is_open = !is_open;
        std::this_thread::sleep_for(std::chrono::seconds(1));
    }

    std::printf("Shutting down.\n");
    dds_delete(participant);
    return EXIT_SUCCESS;
}
