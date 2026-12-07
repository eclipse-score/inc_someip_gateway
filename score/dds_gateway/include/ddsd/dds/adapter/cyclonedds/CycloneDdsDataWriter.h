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

#ifndef DDS_GATEWAY_DDSD_DDS_ADAPTER_CYCLONEDDS_CYCLONEDDSDATAWRITER_H
#define DDS_GATEWAY_DDSD_DDS_ADAPTER_CYCLONEDDS_CYCLONEDDSDATAWRITER_H

#include <cstddef>
#include <mutex>

#include "dds/IDdsPublisher.h"
#include "score/dds_gateway/include/ddsd/dds/adapter/cyclonedds/CycloneDdsParticipant.h"
//#include "dds/IDdsDataWriter.h"
extern "C" {
#include <dds/dds.h>
}
namespace dds::cyclonedds
{

class CycloneDdsDataWriter : public IDdsDataWriter
{
public:
    // CycloneDdsDataWriter();
    explicit CycloneDdsDataWriter(std::shared_ptr<ParticipantAnchor> anchor, dds_entity_t writer_handle);
    ~CycloneDdsDataWriter() override;

    // IDdsDataWriter interface
    DdsStatus write_cdr(const void* payload,
                        size_t size,
                        DataRepresentation repr) override;

    DdsStatus write_cdr(const void* payload,
                        size_t size) override;

private:
    // Later you will store Cyclone DDS handles here
    // e.g. dds_entity_t writer_;
    std::shared_ptr<ParticipantAnchor> anchor_;
    dds_entity_t writer_handle_;
    // One mutex per native writer; independent events/writers do not block each other.
    std::mutex write_mutex_;
};

} // namespace dds::cyclonedds

#endif  // DDS_GATEWAY_DDSD_DDS_ADAPTER_CYCLONEDDS_CYCLONEDDSDATAWRITER_H
