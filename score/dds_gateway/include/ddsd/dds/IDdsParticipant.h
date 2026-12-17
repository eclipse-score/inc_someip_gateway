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
#ifndef DDSGATEWAY_COMMUNICATION_DDS_IDDSPARTICIPANT_H
#define DDSGATEWAY_COMMUNICATION_DDS_IDDSPARTICIPANT_H

#include <memory>
#include <optional>
#include <string_view>
#include <vector>

#include "DdsStatus.h"
#include "IDataType.h"
#include "IDdsPublisher.h"
#include "IDdsSubscriber.h"
#include "IDdsTopic.h"
#include "score/result/result.h"

namespace dds {

/// @brief Interface for a DDS participant.
struct TopicConfig {
    std::string_view name;       // A reference to the complete data type information.
    const IDataType& data_type;  // A reference to the complete data type information.

    ReliabilityQosPolicy reliability{ReliabilityQosPolicy::BestEffort};
    DurabilityQosPolicy durability{DurabilityQosPolicy::Volatile};
    HistoryQosPolicy history{1};
    LivelinessQosPolicy liveliness{};
    ResourceLimitsQosPolicy resource_limits{};
};

/// @brief Interface for a DDS participant, representing a connection to a single DDS domain.
///
/// A participant is the primary container for all DDS entities operating within a single DDS
/// domain. It acts as a factory for creating publishers, subscribers, and topics.
///
/// In a configuration-driven gateway, the central "Gateway Engine" will hold a map of participants,
/// keyed by their domain ID. It will then use the appropriate participant to create the topics and
/// communication endpoints (publishers/subscribers) as defined in the configuration for that
/// domain.
class IDdsParticipant {
   public:
    virtual ~IDdsParticipant() = default;

    /// @brief Creates a DDS publisher for this participant's domain.
    /// @return A result containing a unique pointer to the publisher on success, or an error.
    virtual score::Result<std::unique_ptr<IDdsPublisher>> create_publisher() = 0;

    /// @brief Creates a DDS subscriber for this participant's domain.
    /// @return A result containing a unique pointer to the subscriber on success, or an error.
    virtual score::Result<std::unique_ptr<IDdsSubscriber>> create_subscriber() = 0;

    /// @brief Creates a DDS topic within this participant's domain.
    /// @param config The configuration for the topic.
    /// @return A result containing a shared pointer to the topic on success, or an error.
    ///
    /// @note The "Gateway Engine" typically stores the returned `IDdsTopic` in a map
    ///       (e.g., `std::map<std::string, std::shared_ptr<IDdsTopic>>`) for later use when
    ///       creating DataWriters and DataReaders.
    virtual score::Result<std::shared_ptr<IDdsTopic>> create_topic(const TopicConfig& config) = 0;

    /// @brief Returns a hex-string representation of this participant's DDS GUID.
    virtual score::Result<std::string> get_participant_guid() const = 0;
};

}  // namespace dds

#endif  // DDSGATEWAY_COMMUNICATION_DDS_IDDSPARTICIPANT_H
