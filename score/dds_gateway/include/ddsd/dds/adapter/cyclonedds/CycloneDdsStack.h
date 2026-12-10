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
#ifndef CYCLONEDDS_ADAPTER_CYCLONEDDSSTACK_H
#define CYCLONEDDS_ADAPTER_CYCLONEDDSSTACK_H

#include "score/dds_gateway/include/ddsd/dds/IDdsStack.h"
#include <vector>
#include "score/dds_gateway/include/ddsd/dds/adapter/cyclonedds/CycloneDdsParticipant.h"

namespace dds::cyclonedds
{

/// @brief CycloneDDS implementation of the IDdsStack interface.
class CycloneDdsStack : public IDdsStack 
{
public:
    CycloneDdsStack() = default;
    score::Result<void> StartDispatch() override;
    score::Result<void> StopDispatchAndDrain() override;
    ~CycloneDdsStack() override = default;

    // Delete copy and move semantics
    CycloneDdsStack(const CycloneDdsStack&) = delete;
    CycloneDdsStack& operator=(const CycloneDdsStack&) = delete;
    CycloneDdsStack(CycloneDdsStack&&) = delete;
    CycloneDdsStack& operator=(CycloneDdsStack&&) = delete;

    /// @brief Creates a DDS participant for the specified domain.
    /// @param config Configuration containing the domain ID.
    /// @return Result containing the participant on success, or an error code on failure.
    ///
    /// @note This method delegates to CycloneDdsParticipant::create(), which performs
    ///       all fallible initialization. No exceptions are thrown.
    score::Result<std::unique_ptr<IDdsParticipant>> 
    create_participant(const ParticipantConfig& config) override;

private:
    std::vector<std::weak_ptr<CycloneDdsDispatcher>> dispatchers_;
};

 
} // namespace dds::cyclonedds

#endif // CYCLONEDDS_ADAPTER_CYCLONEDDSSTACK_H