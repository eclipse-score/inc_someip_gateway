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
#ifndef DDSGATEWAY_COMMUNICATION_DDS_IDDSQOS_H
#define DDSGATEWAY_COMMUNICATION_DDS_IDDSQOS_H

#include <cstdint>

namespace dds {
/// @brief Reliability QoS policy.
enum class ReliabilityQosPolicy { BestEffort, Reliable };

/// @brief Durability QoS policy.
enum class DurabilityQosPolicy { Volatile, TransientLocal };

/// @brief History QoS policy.
struct HistoryQosPolicy {
    uint32_t depth{1};
};

/// @brief Liveliness QoS policy kind.
///
/// NEW (Explicit Service Discovery, step 1) -- did not exist in the
/// original stub.
enum class LivelinessQosKind { Automatic, ManualByParticipant, ManualByTopic };

/// @brief Liveliness QoS policy.
struct LivelinessQosPolicy {
    LivelinessQosKind kind{LivelinessQosKind::Automatic};
    uint64_t lease_duration_ms{0};
};

/// @brief Resource limits QoS policy.
struct ResourceLimitsQosPolicy {
    int32_t max_samples{-1};
    int32_t max_instances{-1};
    int32_t max_samples_per_instance{-1};
};

}  // namespace dds

namespace dds_gateway::dds {
using ReliabilityQosPolicy = ::dds::ReliabilityQosPolicy;
using DurabilityQosPolicy = ::dds::DurabilityQosPolicy;
using HistoryQosPolicy = ::dds::HistoryQosPolicy;
using LivelinessQosKind = ::dds::LivelinessQosKind;
using LivelinessQosPolicy = ::dds::LivelinessQosPolicy;
using ResourceLimitsQosPolicy = ::dds::ResourceLimitsQosPolicy;
}  // namespace dds_gateway::dds

#endif  // DDSGATEWAY_COMMUNICATION_DDS_IDDSQOS_H
