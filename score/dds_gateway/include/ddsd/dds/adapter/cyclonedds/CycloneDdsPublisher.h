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

#ifndef DDS_GATEWAY_DDSD_DDS_ADAPTER_CYCLONEDDS_CYCLONEDDSPUBLISHER_H
#define DDS_GATEWAY_DDSD_DDS_ADAPTER_CYCLONEDDS_CYCLONEDDSPUBLISHER_H

#include "score/dds_gateway/include/ddsd/dds/IDdsPublisher.h"
#include "score/dds_gateway/include/ddsd/dds/adapter/cyclonedds/CycloneDdsParticipant.h"
extern "C" {
#include <dds/dds.h>
}

namespace dds::cyclonedds
{

class CycloneDdsPublisher : public IDdsPublisher
{
public:

    CycloneDdsPublisher(std::shared_ptr<ParticipantAnchor> anchor, dds_entity_t publisher_handle);
    ~CycloneDdsPublisher() override;

    CycloneDdsPublisher(const CycloneDdsPublisher&) = delete;
    CycloneDdsPublisher& operator=(const CycloneDdsPublisher&) = delete;
    CycloneDdsPublisher(CycloneDdsPublisher&&) = delete;
    CycloneDdsPublisher& operator=(CycloneDdsPublisher&&) = delete;

    // IDdsPublisher interface
    score::Result<std::unique_ptr<IDdsDataWriter>>
    create_datawriter(std::shared_ptr<IDdsTopic> topic,
                      const DataWriterConfig& config) override;

private:

    std::shared_ptr<ParticipantAnchor> anchor_;
    dds_entity_t publisher_handle_;
};

} // namespace dds::cyclonedds

#endif  // DDS_GATEWAY_DDSD_DDS_ADAPTER_CYCLONEDDS_CYCLONEDDSPUBLISHER_H
