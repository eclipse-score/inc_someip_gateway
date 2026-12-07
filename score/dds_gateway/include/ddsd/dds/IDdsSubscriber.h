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
#ifndef DDSGATEWAY_COMMUNICATION_DDS_IDDSSUBSCRIBER_H
#define DDSGATEWAY_COMMUNICATION_DDS_IDDSSUBSCRIBER_H

#include <cstddef>
#include <memory>

#include "DdsStatus.h"
#include "IDataType.h"
#include "IDdsQOS.h"
#include "IDdsTopic.h"
#include "ISerializedSampleSink.h"
#include "score/result/result.h"

namespace dds {

/// @brief A view over a received, serialized DDS sample.
struct SerializedSampleView {
    const void* data{};
    size_t size{};
    DataRepresentation repr{};
};

/// @brief Architectural Contract for DataAvailableCallback:
/// The `samples->data` pointer provided in the callback is a temporary loan from the
/// DDS stack and is **only valid for the duration of the callback's execution**.
/// The gateway **must** deserialize or copy the data immediately within the callback.
/// It **must not** store the pointer for later use.
/// @brief Callback for when a batch of serialized data is received.
/// @param user_ctx A user-provided context pointer.
/// @param samples A pointer to an array of views over the received serialized data.
/// @param count The number of samples in the array.
/// @note The `samples` pointer and the data it points to are a temporary loan and are only
///       guaranteed to be valid for the duration of the callback's execution.
using DataAvailableCallback = DdsStatus (*)(void* user_ctx, const SerializedSampleView* samples,
                                            size_t count);

/// @brief Callback for when a matched writer's liveliness state changes for
/// this reader.
/// @param user_ctx Context pointer supplied to set_liveliness_changed_callback.
/// @param alive_writer_count Count of writers this reader currently
///        considers alive, AFTER the change that triggered this callback.
/// @param alive_writer_count_change Signed delta vs. the previous count --
///        negative means a writer just went not-alive (this is the signal
///        callers care about for crash detection); positive means a writer
///        (re)joined.
/// @note THREADING: invoked on the DDSD-owned WaitSet dispatch worker; must not block.
using LivelinessChangedCallback = void (*)(void* user_ctx, int32_t alive_writer_count,
                                           int32_t alive_writer_count_change);

/// @brief Interface for a DDS DataReader.
struct DataReaderConfig {
    ReliabilityQosPolicy reliability{ReliabilityQosPolicy::Reliable};
    DurabilityQosPolicy durability{DurabilityQosPolicy::Volatile};
    HistoryQosPolicy history{1};

    // CHANGED (Explicit Service Discovery, step 1): same addition as
    // DataWriterConfig -- see IDdsPublisher.h for the rationale.
    LivelinessQosPolicy liveliness{};
    ResourceLimitsQosPolicy resource_limits{};
};

/// @brief Interface for a DDS DataReader.
class IDdsDataReader {
   public:
    virtual ~IDdsDataReader() = default;
    virtual score::Result<void> SetSerializedSampleSink(ISerializedSampleSink* sink) = 0;

    /// @brief Sets the callback to be invoked when data is available.
    ///  @param cb The function pointer to call.
    ///  @param user_ctx A context pointer to be passed to the callback.
    virtual score::Result<void> set_data_available_callback(DataAvailableCallback cb,
                                                            void* user_ctx) = 0;

    /// @brief Sets the callback to be invoked when a matched writer's
    /// liveliness state changes.
    /// @param cb The function pointer to call.
    /// @param user_ctx A context pointer to be passed to the callback.
    virtual score::Result<void> set_liveliness_changed_callback(LivelinessChangedCallback cb,
                                                                void* user_ctx) = 0;

    /**
     * @brief Disable both listeners and synchronize with all native dispatches.
     *
     * @details Once this returns, the DDS backend guarantees no callback can
     * enter or still be executing with the previously registered user_ctx.
     * Must be called before destroying the callback context or reader owner.
     * Idempotent. Must not be called from a reader listener callback.
     * @return Success after complete quiescence, or an error if quiescence
     * cannot be established (the owner must then retain callback state).
     */
    virtual score::Result<void> StopCallbacksAndDrain() = 0;
};

/// @brief Interface for a DDS subscriber.
class IDdsSubscriber {
   public:
    virtual ~IDdsSubscriber() = default;

    /// @brief Creates a DDS DataReader for a given topic.
    ///  @param topic The topic to read from.
    ///  @param config The configuration for the DataReader.
    /// @return A unique pointer to the DataReader.
    ///
    /// @note In a configuration-driven gateway, the "Gateway Engine" retrieves the `topic`
    /// parameter
    ///       from a map of previously created topics to create the reader for a specific data
    ///       route.
    ///
    /// @note The gateway logic will receive the raw serialized data in the `DataAvailableCallback`.
    ///       It is the gateway's responsibility to then use the appropriate `IDeserializer`
    ///       to deserialize the data. The `IDdsDataReader` itself does not perform deserialization.
    virtual score::Result<std::unique_ptr<IDdsDataReader>> create_datareader(
        std::shared_ptr<IDdsTopic> topic, const DataReaderConfig& config) = 0;
};

}  // namespace dds

#endif  // DDSGATEWAY_COMMUNICATION_DDS_IDDSSUBSCRIBER_H
