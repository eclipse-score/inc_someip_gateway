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
#ifndef DDSGATEWAY_COMMUNICATION_DDS_IDDSSTACK_H
#define DDSGATEWAY_COMMUNICATION_DDS_IDDSSTACK_H

#include <memory>

#include "DdsStatus.h"
#include "IDdsParticipant.h"
#include "score/dds_gateway/include/error/DdsGwError.h"
#include "score/result/result.h"

namespace dds {

/// @brief Interface for a DDS stack implementation.
struct ParticipantConfig {
    uint32_t domain_id{0};
};

/// @brief Top-level interface for a DDS stack implementation (e.g., CycloneDDS).
class IDdsStack {
   public:
    virtual ~IDdsStack() = default;
    virtual score::Result<void> StartDispatch() = 0;
    virtual score::Result<void> StopDispatchAndDrain() = 0;

    /// @brief Creates a DDS participant.
    /// @param config The configuration for the participant, specifying details like the DDS domain
    /// ID.
    /// @return A result containing a unique pointer to the participant on success, or an error.
    virtual score::Result<std::unique_ptr<IDdsParticipant>> create_participant(
        const ParticipantConfig& config) = 0;
};

}  // namespace dds

namespace dds_gateway::dds {
using IDdsParticipant = ::dds::IDdsParticipant;
using IDdsPublisher = ::dds::IDdsPublisher;
using IDdsSubscriber = ::dds::IDdsSubscriber;
using IDdsTopic = ::dds::IDdsTopic;
using IDdsStack = ::dds::IDdsStack;
using IDdsDataWriter = ::dds::IDdsDataWriter;
using IDdsDataReader = ::dds::IDdsDataReader;
using DataWriterConfig = ::dds::DataWriterConfig;
using DataReaderConfig = ::dds::DataReaderConfig;
using DdsStatus = ::dds::DdsStatus;
using SerializedSampleView = ::dds::SerializedSampleView;
using ParticipantConfig = ::dds::ParticipantConfig;
using TopicConfig = ::dds::TopicConfig;
using DdsGwError = ::dds::DdsGwError;
}  // namespace dds_gateway::dds

#endif  // DDSGATEWAY_COMMUNICATION_DDS_IDDSSTACK_H
