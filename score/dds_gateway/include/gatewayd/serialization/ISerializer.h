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
#ifndef DDSGATEWAY_COMMUNICATION_DDS_ISERIALIZER_H
#define DDSGATEWAY_COMMUNICATION_DDS_ISERIALIZER_H

#include "score/dds_gateway/include/ddsd/dds/IDataType.h"
#include "score/mw/com/types.h"
#include "score/result/result.h"
#include <cstddef>

namespace dds
{

/// @brief Interface for serializing data.
class ISerializer
{
  public:
    virtual ~ISerializer() = default;

    /// @brief Serializes LoLa data to a DDS sample.
    /// This method is called by the gateway's bridging logic when it receives a LoLa sample
    /// that needs to be published to the DDS network.
    ///
    /// @param mwcom_sample A SamplePtr to the generic LoLa data. For `mw::com` (LoLa), this sample
    ///        is a pointer to the raw C++ struct in shared memory (zero-copy).
    ///
    /// @note In the fully dynamic model, the implementation of this method does NOT have compile-time
    ///       knowledge of the C++ struct. Instead, it uses the `type_definition` provided by the `IDataType`.
    ///       A best-practice implementation will "compile" this type definition at startup into an
    ///       optimized set of operations (e.g., an array of `FieldOp` structs). At runtime, this
    ///       method executes that pre-compiled program
    ///       to efficiently read member values from the `mwcom_sample` raw memory and write them
    ///       into the DDS CDR format.
    ///        and serializing them into the DDS CDR format in the `dds_sample` buffer.
    ///
    /// @param type The data type information for serialization.
    /// @param dds_sample Pointer to the destination buffer for the DDS sample.
    /// @param dds_capacity The capacity of the dds_sample buffer.
    ///        This capacity is determined by the gateway logic by calling `IDataType::max_serialized_size()`
    ///        on the corresponding `type`. The gateway is responsible for allocating a buffer of this size
    ///        (e.g., from a pre-allocated memory pool) before calling this function.
    /// @return The number of bytes serialized on success, or an error.
    virtual score::Result<size_t> serialize(const score::mw::com::SamplePtr<void>& mwcom_sample,
                                            const IDataType& type,
                                            void* dds_sample,
                                            size_t dds_capacity) = 0;
};

/// @brief Interface for deserializing data.
class IDeserializer
{
  public:
    virtual ~IDeserializer() = default;

    /// @brief Deserializes a DDS sample to LoLa data.
    /// This method is called by the gateway's bridging logic when it receives a DDS sample
    /// from the network that needs to be published to a LoLa application.
    ///
    /// @param dds_sample Pointer to the raw DDS sample received from the network.
    /// @param dds_size The size of the received DDS sample.
    /// @param mwcom_sample A SampleAllocateePtr for the generic LoLa data destination. The gateway
    ///        logic allocates this sample from the LoLa framework before calling this function.
    /// @param type The data type information for deserialization.
    /// @return A result indicating success or failure.
    virtual score::Result<void> deserialize(const void* dds_sample,
                                            size_t dds_size,
                                            const score::mw::com::SampleAllocateePtr<void>& mwcom_sample,
                                            const IDataType& type) = 0;
};

} // namespace dds

#endif // DDSGATEWAY_COMMUNICATION_DDS_ISERIALIZER_H
