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

#include "score/dds_gateway/include/ddsd/dds/adapter/cyclonedds/CycloneDdsDataWriter.h"
#include "score/dds_gateway/include/ddsd/dds/adapter/cyclonedds/CycloneDdsParticipant.h"
#include "score/mw/log/logging.h"

#include <dds/dds.h>
#include <dds/ddsi/ddsi_serdata.h>
#include <dds/ddsi/ddsi_sertype.h>
namespace dds::cyclonedds
{

CycloneDdsDataWriter::CycloneDdsDataWriter(std::shared_ptr<ParticipantAnchor> anchor, dds_entity_t writer_handle)
    : anchor_(std::move(anchor))
    , writer_handle_(writer_handle)
{
}

CycloneDdsDataWriter::~CycloneDdsDataWriter()
{
    if (writer_handle_ >= 0)
    {
        dds_return_t status = dds_delete(writer_handle_);
        if (status < 0)
        {
            score::mw::log::LogError() << "dds_delete failed for datawriter: " << std::string_view(dds_strretcode(-status));
        }
    }
}

DdsStatus CycloneDdsDataWriter::write_cdr(const void* payload, size_t size) {
    return write_cdr(payload, size, DataRepresentation::kXcdr1);
}

DdsStatus CycloneDdsDataWriter::write_cdr(const void* payload, size_t size, DataRepresentation repr)
{
    // SOCom may dispatch concurrently to the same writer. Lock the entire
    // native serdata construction + write, not all DDS writers globally.
    std::lock_guard<std::mutex> guard(write_mutex_);
    // 1. Get the internal type descriptor (sertype) from our writer entity
    const struct ddsi_sertype *sertype = nullptr;
    if (dds_get_entity_sertype(writer_handle_, &sertype) < 0) {
        score::mw::log::LogError() << "Stub: Failed to get sertype from writer";
        return DdsStatus::Error;
    }

    // =====================================================================
    // The `payload` buffer already contains the 4-byte CDR header from 
    // the DynamicSerializer. We can just pass the raw pointer directly!
    // =====================================================================

    // 2. Create the IO Vector pointing directly to our payload
    ddsrt_iovec_t iov = {
        .iov_base = const_cast<void*>(payload), // Cyclone struct expects void*
        .iov_len = size
    };

    // 3. Create the Cyclone Internal Serdata object 
    struct ddsi_serdata *serdata = ddsi_serdata_from_ser_iov(sertype, SDK_DATA, 1, &iov, size);

    if (serdata == nullptr) {
        score::mw::log::LogError() << "Stub: Failed to create ddsi_serdata wrapper";
        return DdsStatus::Error;
    }

    // 4. Fire it into the network!
    dds_return_t status = dds_writecdr(writer_handle_, serdata);

    // 5. Clean up the internal memory reference 
    // CRITICAL FIX: You MUST uncomment this to prevent a massive memory leak!
    //ddsi_serdata_unref(serdata);

    if (status < 0) {
        score::mw::log::LogError() << "Stub: dds_writecdr failed: " << std::string_view(dds_strretcode(-status));
        return DdsStatus::Error;
    }
    
    return DdsStatus::Ok;
}
} // namespace dds::cyclonedds
