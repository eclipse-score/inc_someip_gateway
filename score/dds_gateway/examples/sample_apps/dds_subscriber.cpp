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
 * dds_test_subscriber/main.cpp
 *
 * Standalone verification tool: subscribes directly to the DDS topic ddsd
 * publishes to, using raw CycloneDDS C API (no dependency on the gateway's
 * IDdsStack/IDdsTopic abstractions -- this is a quick probe, not part of the
 * gateway itself).
 *
 * ddsd registered its topic's type via Cyclone's Dynamic Types API
 * (CycloneDdsTopic::build_dynamic_type), which publishes real XTypes type
 * information over discovery -- so a reader needs a *structurally
 * compatible* type to match, not just any raw-byte reader. This tool builds
 * the same {door_id: uint8, is_open: bool} dynamic type independently to
 * satisfy that requirement, hardcoded rather than driven by gw_config.json,
 * since it's meant to verify one specific route quickly.
 *
 * Once matched, it reads raw CDR bytes exactly the way your own
 * CycloneDdsDataReader::dispatch_samples() already does (dds_takecdr +
 * ddsi_serdata_to_ser_ref), then manually decodes the two DoorStatus fields
 * after skipping the 4-byte CDR encapsulation header.
 *
 * Usage: dds_test_subscriber [domain_id] [topic_name]
 *   defaults: domain_id=0, topic_name="vehicle/door_status"
 ********************************************************************************/
extern "C" {
#include "dds/dds.h"
#include "dds/ddsi/ddsi_serdata.h"
#include "dds/ddsi/ddsi_sertype.h"
}

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>
#include <vector>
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
    const char* topic_name = "vehicle/door_status";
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

    // BEST_EFFORT to match ddsd's writer QoS (CycloneDdsTopic::create_topic_entity).
    dds_qos_t* qos = dds_create_qos();
    dds_qset_reliability(qos, DDS_RELIABILITY_BEST_EFFORT, DDS_SECS(0));
    dds_entity_t reader = dds_create_reader(participant, topic, qos, nullptr);
    dds_delete_qos(qos);
    if (reader < 0) {
        std::fprintf(stderr, "dds_create_reader failed: %s\n", dds_strretcode(-reader));
        return EXIT_FAILURE;
    }

    std::printf("Listening on domain %d, topic '%s'...\n", domain_id, topic_name);

    while (!g_shutdown.load(std::memory_order_acquire)) {
        struct ddsi_serdata* sd = nullptr;
        dds_sample_info_t info{};

        dds_return_t n = dds_takecdr(reader, &sd, 1, &info, DDS_ANY_STATE);
        if (n < 0) {
            std::fprintf(stderr, "dds_takecdr failed: %s\n", dds_strretcode(-n));
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            continue;
        }
        if (n == 0 || sd == nullptr) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            continue;
        }
        if (!info.valid_data) {
            ddsi_serdata_unref(sd);
            continue;
        }

        const size_t total_size = ddsi_serdata_size(sd);
        std::vector<uint8_t> buf(total_size);
        size_t copied = 0;
        ddsrt_iovec_t iov{};
        while (copied < total_size) {
            struct ddsi_serdata* ref = ddsi_serdata_to_ser_ref(sd, copied, total_size - copied, &iov);
            if (ref == nullptr || iov.iov_base == nullptr || iov.iov_len == 0) {
                if (ref != nullptr) {
                    ddsi_serdata_to_ser_unref(ref, &iov);
                }
                break;
            }
            std::memcpy(buf.data() + copied, iov.iov_base, iov.iov_len);
            copied += iov.iov_len;
            ddsi_serdata_to_ser_unref(ref, &iov);
        }
        ddsi_serdata_unref(sd);

        // Skip the 4-byte CDR encapsulation header, then read the payload:
        // id (uint8) then is_open (bool) -- no padding needed, both are
        // 1-byte-aligned, matching DynamicSerializer's layout exactly.
        if (copied >= 6) {
            const uint8_t id_val = buf[4];
            const bool is_open = buf[5] != 0;
            std::printf("Received %s{%s=%u, is_open=%s}\n", type_name, id_field_name, static_cast<unsigned>(id_val),
                        is_open ? "true" : "false");
        } else {
            std::printf("Received sample too small (%zu bytes), dropping\n", copied);
        }
    }

    std::printf("Shutting down.\n");
    dds_delete(participant);
    return EXIT_SUCCESS;
}
