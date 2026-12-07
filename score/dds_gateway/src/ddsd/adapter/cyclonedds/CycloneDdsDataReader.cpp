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
#include "score/dds_gateway/include/ddsd/dds/adapter/cyclonedds/CycloneDdsDataReader.h"
#include "score/dds_gateway/include/ddsd/dds/adapter/cyclonedds/CycloneDdsParticipant.h"
#include "score/dds_gateway/include/ddsd/dds/IDataType.h"
#include "score/dds_gateway/include/error/DdsGwError.h"
#include "score/mw/log/logging.h"
#include <array>
#include <score/span.hpp>
#include <cstring>
#include <string_view>
 
extern "C" {
    #include "dds/ddsi/ddsi_sertype.h"
    #include "dds/ddsi/ddsi_serdata.h"
}
namespace dds::cyclonedds
{
 
CycloneDdsDataReader::CycloneDdsDataReader(std::shared_ptr<ParticipantAnchor> anchor, dds_entity_t reader_handle)
    : anchor_(std::move(anchor))
    , reader_handle_(reader_handle)
{
    //std::cout << "Successfully created DDS DataReader." << std::endl;
}
 
CycloneDdsDataReader::~CycloneDdsDataReader()
{
    if (anchor_ && anchor_->dispatcher) anchor_->dispatcher->Unregister(*this);
    if (reader_handle_ >= 0)
    {
        dds_return_t status = dds_delete(reader_handle_);
        if (status < 0)
        {
            score::mw::log::LogError() << "dds_delete failed for datareader: " << std::string_view(dds_strretcode(-status));
        }
    }
}
 
score::Result<void> CycloneDdsDataReader::set_data_available_callback(DataAvailableCallback cb, void* ctx) {
    std::lock_guard<std::mutex> lock(callback_mutex_);
    if (configuration_frozen_ || sample_sink_) return score::MakeUnexpected(dds::DdsGwError::PreconditionNotMet);
    callback_=cb; user_ctx_=ctx; return {};
}

score::Result<void> CycloneDdsDataReader::set_liveliness_changed_callback(LivelinessChangedCallback cb, void* ctx) {
    std::lock_guard<std::mutex> lock(callback_mutex_);
    if (configuration_frozen_) return score::MakeUnexpected(dds::DdsGwError::PreconditionNotMet);
    liveliness_callback_=cb; liveliness_user_ctx_=ctx; return {};
}

score::Result<void> CycloneDdsDataReader::SetSerializedSampleSink(ISerializedSampleSink* sink) {
    std::lock_guard<std::mutex> lock(callback_mutex_);
    if (configuration_frozen_ || callback_ || !sink) return score::MakeUnexpected(dds::DdsGwError::PreconditionNotMet);
    sample_sink_=sink; return {};
}

void CycloneDdsDataReader::FreezeConfiguration() noexcept {
    std::lock_guard<std::mutex> lock(callback_mutex_);
    configuration_frozen_=true;
}

void CycloneDdsDataReader::DispatchData() noexcept {
// TODO(DDSD): Replace the hard-coded batch limit (16) with a
// configurable or capacity-derived value.
// This limit ensures fairness between readers sharing the same
// WaitSet worker, preventing a busy reader from starving others.
// Evaluate the optimal value based on configured DDS history depth,
// number of readers, throughput, and latency requirements.
    score::mw::log::LogInfo() << "[ddsd] DispatchData() invoked on reader " << reader_handle_;
    for (std::size_t i=0; i<32U; ++i) { // bounded batch; not a reader-count limit
        auto result=dispatch_samples();
        if (!result.has_value() || !result.value()) break;
        // No sample: stop this batch rather than busy-polling a drained reader.
     }
}

void CycloneDdsDataReader::DispatchLiveliness() noexcept {
    dds_liveliness_changed_status_t status{};
    if (dds_get_liveliness_changed_status(reader_handle_,&status)==DDS_RETCODE_OK && liveliness_callback_)
        liveliness_callback_(liveliness_user_ctx_,status.alive_count,status.alive_count_change);
}
 
score::Result<bool>
CycloneDdsDataReader::dispatch_samples()
{
    // TODO: Support taking multiple samples as per the configured queue_depth
    //       instead of taking only 1 sample. If multiple samples are queued,
    //       taking only one sample here risks delayed dispatch depending on
    //       native DDS listener re-notification behavior.
    struct ddsi_serdata* sd         = nullptr;
    dds_sample_info_t   sample_info = {};
 
    dds_return_t n = dds_takecdr(
        reader_handle_,
        &sd,
        1,
        &sample_info,
        DDS_ANY_STATE);
    
    if (n > 0) {
        score::mw::log::LogInfo() << "[ddsd] dds_takecdr returned sample on reader="
                                  << reader_handle_ << ", valid_data=" << sample_info.valid_data;
    }
    
    if (n < 0) {
        score::mw::log::LogError()
            << "[dispatch_samples] dds_takecdr failed: " << std::string_view(dds_strretcode(-n));
        return score::MakeUnexpected(dds::DdsGwError::BadParameter);
    }
 
    if (n == 0)
        return false;

    if (!sd) {
        return score::MakeUnexpected(dds::DdsGwError::PreconditionNotMet);
    }
 
    if (!callback_ && !sample_sink_) { ddsi_serdata_unref(sd); return true; }
 
    if (!sample_info.valid_data) {
        ddsi_serdata_unref(sd);
        return true;
    }
 
    const size_t total_size = ddsi_serdata_size(sd);
 
    // Application data goes directly into the SOCom writable SHM allocation.
    // Admin Topic retains its small callback buffer; no 64 KiB route limit.
    ISerializedSampleSink::Buffer target{};
    bool sink_active=false;
    if (sample_sink_) {
        if (sample_sink_->Acquire(total_size,target)!=DdsStatus::Ok) { ddsi_serdata_unref(sd); return true; }
        sink_active=true;
    } else {
        if (total_size>kAdminCdrCapacity) { ddsi_serdata_unref(sd); return score::MakeUnexpected(dds::DdsGwError::OutOfResources); }
        target.data=admin_buffer_.data();
        target.capacity=kAdminCdrCapacity;
    }
 
    std::size_t copied=0;
    bool valid=true;
    while (copied<total_size) {
        ddsrt_iovec_t fragment{};
        auto* ref=ddsi_serdata_to_ser_ref(sd,copied,total_size-copied,&fragment);
        if (!ref || !fragment.iov_base || !fragment.iov_len ||
            fragment.iov_len>total_size-copied || fragment.iov_len>target.capacity-copied) {
            if (ref) ddsi_serdata_to_ser_unref(ref,&fragment);
            valid=false; break;
        }
 
        std::memcpy(target.data+copied,fragment.iov_base,fragment.iov_len);
        copied+=fragment.iov_len;
        ddsi_serdata_to_ser_unref(ref,&fragment);
    }
 
    
    ddsi_serdata_unref(sd);
 
    if (!valid) {
        if (sink_active) sample_sink_->Abort();
        return score::MakeUnexpected(dds::DdsGwError::PreconditionNotMet);
    }
    if (sink_active) {
        auto status=sample_sink_->Commit(copied);
        if (status!=DdsStatus::Ok) return score::MakeUnexpected(dds::DdsGwError::BadParameter);
    } else if (callback_) {
        SerializedSampleView view{};
        view.data=target.data; view.size=copied;
        callback_(user_ctx_,&view,1);
    }

    return true;
}

score::Result<void> CycloneDdsDataReader::StopCallbacksAndDrain() {
    callback_drain_.StopAccepting();
    if (anchor_ && anchor_->dispatcher) {
        auto stopped = anchor_->dispatcher->StopAndDrain();
        if (!stopped.has_value()) return stopped;
    }
    return callback_drain_.WaitForDrain();
}

} // namespace dds::cyclonedds