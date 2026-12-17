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
#ifndef DDS_GATEWAY_RUNTIME_RUNTIMECAPACITY_H
#define DDS_GATEWAY_RUNTIME_RUNTIMECAPACITY_H

#include <cstddef>

namespace dds_gateway::runtime {

/**
 * @brief Gateway-wide initialization capacity.
 *
 * There is no standalone CalculateCapacity() pass.
 *
 * ConfigParser fills configuration-derived counts.
 * BuildTypeRegistry fills datatype-derived maxima.
 *
 * Once both stages succeed, GatewayRuntime takes
 * ownership of this structure and treats it as immutable.
 *
 * All aggregate additions must use checked arithmetic.
 */
struct RuntimeCapacity final {
    // ConfigParser responsibilities
    std::size_t local_services{0};
    std::size_t remote_services{0};

    std::size_t local_events{0};
    std::size_t remote_events{0};

    std::size_t mwcom_to_dds_routes{0};
    std::size_t dds_to_mwcom_routes{0};

    std::size_t dds_domains{0};
    std::size_t route_references{0};

    std::size_t outgoing_sd_connectors{0};
    std::size_t incoming_sd_connectors{0};

    std::size_t admin_topics{0};

    // BuildTypeRegistry responsibilities
    std::size_t max_native_sample_bytes{0};
    std::size_t max_cdr_sample_bytes{0};
};

} // namespace dds_gateway::runtime

#endif  // DDS_GATEWAY_RUNTIME_RUNTIMECAPACITY_H
