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
#include "score/dds_gateway/include/ddsd/dds/adapter/cyclonedds/CycloneDdsStack.h"
#include "score/dds_gateway/include/ddsd/dds/adapter/cyclonedds/CycloneDdsParticipant.h"
#include "score/dds_gateway/include/ddsd/dds/IDdsParticipant.h"
#include "score/dds_gateway/include/error/DdsGwError.h"
#include <exception>

extern "C" {
#include <dds/dds.h>
}

namespace dds::cyclonedds
{

score::Result<std::unique_ptr<IDdsParticipant>> CycloneDdsStack::create_participant(const ParticipantConfig& config)
{
    // Attempt to create the CycloneDDS participant
    dds_entity_t participant_handle =
        dds_create_participant(static_cast<dds_domainid_t>(config.domain_id), nullptr, nullptr);

    if (participant_handle < 0)
    {
        score::mw::log::LogError() << "Failed to create DDS participant for domain " << config.domain_id << ": "
                                   << dds_strretcode(-participant_handle);
        return score::MakeUnexpected(dds::DdsGwError::ParticipantCreationFailed);
    }

    score::mw::log::LogInfo() << "Successfully created DDS Participant for domain " << config.domain_id;

    // Only construct the object if participant creation succeeded
    auto participant = std::make_unique<CycloneDdsParticipant>(participant_handle, config.domain_id);

    dispatchers_.push_back(participant->Dispatcher());
    return score::Result<std::unique_ptr<IDdsParticipant>>(std::move(participant));
};

score::Result<void> CycloneDdsStack::StartDispatch() {
    for (auto& weak : dispatchers_) {
        if (auto dispatcher = weak.lock()) {
            auto result = dispatcher->Start();
            if (!result.has_value()) {
                // Previously started domains still hold callback pointers.
                // Never return to Create/Start while rollback leaves them live.
                if (!StopDispatchAndDrain().has_value()) std::terminate();
                return score::Unexpected{result.error()};
            }
        }
    }
    return {};
}

score::Result<void> CycloneDdsStack::StopDispatchAndDrain() {
    score::Result<void> first_error{};
    for (auto& weak : dispatchers_) {
        if (auto dispatcher = weak.lock()) {
            auto result = dispatcher->StopAndDrain();
            if (!result.has_value() && first_error.has_value()) first_error = result;
        }
    }
    return first_error;
}
}  // namespace dds::cyclonedds
