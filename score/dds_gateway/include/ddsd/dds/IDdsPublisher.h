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
#ifndef DDSGATEWAY_COMMUNICATION_DDS_IDDSPUBLISHER_H
#define DDSGATEWAY_COMMUNICATION_DDS_IDDSPUBLISHER_H

#include <memory>

#include "DdsStatus.h"
#include "IDataType.h"
#include "IDdsQOS.h"
#include "IDdsTopic.h"
#include "score/result/result.h"

namespace dds {

/// @brief Interface for a DDS DataWriter.
struct DataWriterConfig {
    ReliabilityQosPolicy reliability{ReliabilityQosPolicy::Reliable};
    DurabilityQosPolicy durability{DurabilityQosPolicy::Volatile};
    HistoryQosPolicy history{1};
    LivelinessQosPolicy liveliness{};
    ResourceLimitsQosPolicy resource_limits{};
};

/// @brief Interface for a DDS DataWriter.
class IDdsDataWriter {
   public:
    virtual ~IDdsDataWriter() = default;

    /// @brief Writes a pre-serialized data sample (CDR stream) to the DDS network.
    ///
    /// The payload is expected to be a complete CDR stream, including the 4-byte
    /// encapsulation header (e.g., XCDR1). The DDS stack implementation
    /// is responsible for writing this byte stream to the network.
    ///
    /// @param payload Pointer to the serialized byte buffer, including the encapsulation header.
    /// @param size The size of the payload.
    /// @param repr The data representation of the payload. This overload is for cases where the
    ///        representation is passed explicitly. The backend implementation may use this to
    ///        validate that it matches the header found in the payload, returning
    ///        `DdsStatus::BadParameter` on mismatch.
    virtual DdsStatus write_cdr(const void* payload, size_t size, DataRepresentation repr) = 0;

    /// @brief Writes a pre-serialized data sample (CDR stream) using a default representation.
    /// This overload is for implementations where the DataWriter is pre-configured with a
    /// default data representation, simplifying the call site.
    /// @param payload Pointer to the serialized byte buffer, including the encapsulation header.
    /// @param size The size of the payload.
    virtual DdsStatus write_cdr(const void* payload, size_t size) = 0;
};

/// @brief Interface for a DDS publisher.
class IDdsPublisher {
   public:
    virtual ~IDdsPublisher() = default;

    /// @brief Creates a DDS DataWriter for a given topic.
    /// @param topic The topic to write to.
    /// @param config The configuration for the DataWriter.
    /// @return A unique pointer to the DataWriter.
    ///
    /// @note In a configuration-driven gateway, the "Gateway Engine" will call this method to
    /// create
    ///       writers for specific topics defined in the JSON configuration. It retrieves the
    ///       `topic` parameter from a map of previously created topics. The resulting
    ///       `IDdsDataWriter` is then used as an endpoint for the gateway's data routes (e.g., for
    ///       a LoLa-to-DDS or DDS-to-DDS bridge).
    ///
    /// @note The gateway logic uses an `ISerializer` to create the serialized CDR stream *before*
    ///       calling `write_cdr`. The `IDdsDataWriter` itself operates on the already-serialized
    ///       data and does not use the `ISerializer`.
    virtual score::Result<std::unique_ptr<IDdsDataWriter>> create_datawriter(
        std::shared_ptr<IDdsTopic> topic, const DataWriterConfig& config) = 0;
};

}  // namespace dds

#endif  // DDSGATEWAY_COMMUNICATION_DDS_IDDSPUBLISHER_H
