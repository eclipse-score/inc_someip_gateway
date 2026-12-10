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

#ifndef DDS_GATEWAY_DDSD_DDS_ADAPTER_CYCLONEDDS_CYCLONEDDSPARTICIPANT_H
#define DDS_GATEWAY_DDSD_DDS_ADAPTER_CYCLONEDDS_CYCLONEDDSPARTICIPANT_H

#include <memory>
#include "score/dds_gateway/include/ddsd/dds/adapter/cyclonedds/CycloneDdsDispatcher.h"

#include "score/dds_gateway/include/ddsd/dds/IDdsParticipant.h"
#include "score/mw/log/logging.h"
#include <unordered_set>
#include <string>
#include <string_view>
extern "C" {
#include <dds/dds.h>
}

namespace dds::cyclonedds
{

/// @brief A lifetime anchor for a DDS participant.
/// This object's lifetime is shared between the CycloneDdsParticipant and all
/// its child entities (Topics, Publishers, etc.) to ensure the participant
/// is not deleted until all dependent objects are also destroyed.
struct ParticipantAnchor
{
    explicit ParticipantAnchor(dds_entity_t handle) : participant_handle(handle), dispatcher(std::make_shared<CycloneDdsDispatcher>(handle)) {}
    ~ParticipantAnchor()
    {
        dispatcher.reset(); // WaitSet and worker must be gone before participant.
        if (participant_handle >= 0) {
            dds_return_t status = dds_delete(participant_handle);
            if (status < 0) {
                score::mw::log::LogError() << "dds_delete failed for participant: " << std::string_view(dds_strretcode(-status));
            }
        }
    }

    ParticipantAnchor(const ParticipantAnchor&) = delete;
    ParticipantAnchor& operator=(const ParticipantAnchor&) = delete;
    ParticipantAnchor(ParticipantAnchor&&) = delete;
    ParticipantAnchor& operator=(ParticipantAnchor&&) = delete;

    const dds_entity_t participant_handle;
    std::shared_ptr<CycloneDdsDispatcher> dispatcher;
};

class CycloneDdsParticipant : public IDdsParticipant
{
public:
    CycloneDdsParticipant(dds_entity_t participant_handle, uint32_t domain_id);
    ~CycloneDdsParticipant() override = default;
    std::shared_ptr<CycloneDdsDispatcher> Dispatcher() const noexcept { return participant_anchor_->dispatcher; }

    // Delete copy/move constructors and assignment operators
    CycloneDdsParticipant(const CycloneDdsParticipant&) = delete;
    CycloneDdsParticipant& operator=(const CycloneDdsParticipant&) = delete;
    CycloneDdsParticipant(CycloneDdsParticipant&&) = delete;
    CycloneDdsParticipant& operator=(CycloneDdsParticipant&&) = delete;

    score::Result<std::unique_ptr<IDdsPublisher>>
    create_publisher() override;

    score::Result<std::unique_ptr<IDdsSubscriber>>
    create_subscriber() override;

    // IDdsParticipant interface
    score::Result<std::shared_ptr<IDdsTopic>>
    create_topic(const TopicConfig& config) override;
    
    // NEW (Explicit Service Discovery, point 3): see IDdsParticipant.h.
    score::Result<std::string>
    get_participant_guid() const override;

private:
    std::shared_ptr<ParticipantAnchor> participant_anchor_;
    uint32_t domain_id_;
    std::unordered_set<std::string_view> registered_topic_names_;
};
} // namespace dds::cyclonedds

#endif  // DDS_GATEWAY_DDSD_DDS_ADAPTER_CYCLONEDDS_CYCLONEDDSPARTICIPANT_H
