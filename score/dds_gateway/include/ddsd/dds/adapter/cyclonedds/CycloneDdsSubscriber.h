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

#ifndef DDS_GATEWAY_DDSD_DDS_ADAPTER_CYCLONEDDS_CYCLONEDDSSUBSCRIBER_H
#define DDS_GATEWAY_DDSD_DDS_ADAPTER_CYCLONEDDS_CYCLONEDDSSUBSCRIBER_H

#include "score/dds_gateway/include/ddsd/dds/IDdsSubscriber.h"
#include "score/dds_gateway/include/ddsd/dds/adapter/cyclonedds/CycloneDdsParticipant.h"
extern "C" {
#include <dds/dds.h>
}

namespace dds::cyclonedds
{

class CycloneDdsSubscriber : public IDdsSubscriber
{
public:
    CycloneDdsSubscriber(std::shared_ptr<ParticipantAnchor> anchor, dds_entity_t subscriber_handle);
    ~CycloneDdsSubscriber() override;

    CycloneDdsSubscriber(const CycloneDdsSubscriber&) = delete;
    CycloneDdsSubscriber& operator=(const CycloneDdsSubscriber&) = delete;
    CycloneDdsSubscriber(CycloneDdsSubscriber&&) = delete;
    CycloneDdsSubscriber& operator=(CycloneDdsSubscriber&&) = delete;

    // IDdsSubscriber interface
    score::Result<std::unique_ptr<IDdsDataReader>>
    create_datareader(std::shared_ptr<IDdsTopic> topic,
                      const DataReaderConfig& config) override;

private:
    std::shared_ptr<ParticipantAnchor> anchor_;
    dds_entity_t subscriber_handle_;
};

} // namespace dds::cyclonedds

#endif  // DDS_GATEWAY_DDSD_DDS_ADAPTER_CYCLONEDDS_CYCLONEDDSSUBSCRIBER_H
