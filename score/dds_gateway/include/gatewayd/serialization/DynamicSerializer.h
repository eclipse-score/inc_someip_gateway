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
#ifndef DDSGATEWAY_GATEWAYD_DYNAMICSERIALIZER_H
#define DDSGATEWAY_GATEWAYD_DYNAMICSERIALIZER_H

#include "score/dds_gateway/include/types/IDataType.h"
#include "score/dds_gateway/include/types/GatewayTypes.h"
#include "score/result/result.h"

#include <cstddef>
#include <cstdint>

namespace dds_gateway::dds {

/**
 * @brief Stateless native/CDR serializer.
 *
 * There is no global encoding member.
 *
 * The representation is read from the compiled
 * datatype supplied with each operation.
 */
class DynamicSerializer final {
public:
    /**
     * @brief Serialize one native sample.
     *
     * Select XCDR1 or XCDR2 using
     * type.DefaultRepresentation().
     *
     * Write the corresponding CDR encapsulation header.
     *
     * destination is caller-owned writable storage.
     *
     * Return the actual serialized byte count.
     */
    score::Result<std::size_t> Serialize(
        const void* native_sample,
        std::size_t native_capacity,
        const IDataType& type,
        std::uint8_t* destination,
        std::size_t destination_capacity) const;

    /**
     * @brief Deserialize an incoming CDR sample.
     *
     * Read and validate the encapsulation identifier.
     *
     * Under the current strict receive policy, reject
     * samples whose representation differs from the
     * datatype's configured default.
     *
     * Validate source length and destination capacity
     * before writing native data.
     */
    score::Result<void> Deserialize(
        service::ByteView cdr,
        const IDataType& type,
        void* native_destination,
        std::size_t native_capacity) const;
};

} // namespace dds_gateway::dds

#endif // DDSGATEWAY_GATEWAYD_DYNAMICSERIALIZER_H
