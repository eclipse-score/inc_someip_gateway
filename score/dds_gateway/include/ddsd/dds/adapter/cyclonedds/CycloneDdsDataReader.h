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
#ifndef DDS_GATEWAY_DDSD_DDS_ADAPTER_CYCLONEDDS_CYCLONEDDSDATAREADER_H
#define DDS_GATEWAY_DDSD_DDS_ADAPTER_CYCLONEDDS_CYCLONEDDSDATAREADER_H
#include <array>
#include <vector>
#include <atomic>
#include <cstdint>
#include <mutex>
#include "score/dds_gateway/include/ddsd/CallbackDrain.h"
#include "score/dds_gateway/include/ddsd/dds/IDdsSubscriber.h"
#include "score/dds_gateway/include/ddsd/dds/adapter/cyclonedds/CycloneDdsParticipant.h"
#include "score/dds_gateway/include/ddsd/dds/IDataType.h"
extern "C"{
    #include <dds/dds.h>
}
namespace dds::cyclonedds
{
class CycloneDdsDataReader : public IDdsDataReader
{
public:
    explicit CycloneDdsDataReader(std::shared_ptr<ParticipantAnchor> anchor, dds_entity_t reader_handle);

    ~CycloneDdsDataReader() override;

    dds_entity_t NativeHandle() const noexcept { return reader_handle_; }
    void FreezeConfiguration() noexcept;
    score::Result<void> SetSerializedSampleSink(ISerializedSampleSink* sink) override;
    void DispatchData() noexcept;
    void DispatchLiveliness() noexcept;

    // IDdsDataReader interface
    score::Result<void>
    set_data_available_callback(DataAvailableCallback cb,
                                void* user_ctx) override;
    
    // NEW (Explicit Service Discovery -- crash/liveliness-loss detection)
    score::Result<void> set_liveliness_changed_callback(dds::LivelinessChangedCallback cb, void* user_ctx) override;

    /** @copydoc IDdsDataReader::StopCallbacksAndDrain */
    score::Result<void> StopCallbacksAndDrain() override;
    
private:
    score::Result<bool> dispatch_samples();


    // Store callback for later use
    std::shared_ptr<ParticipantAnchor> anchor_;
    dds_entity_t reader_handle_;
    ISerializedSampleSink* sample_sink_{nullptr};
    std::mutex callback_mutex_;
    bool configuration_frozen_{false};
    DataAvailableCallback callback_{nullptr};
    void* user_ctx_{nullptr};
    // Admin Topic only: bounded CDR schema (GUID <= 63 chars). Application
    // events use transport-owned SHM and never pass through this buffer.
    // AdminTopicBuilder::GetAdminTopicDataType() currently declares
    // max_xcdr1_bytes = 256. Keep this aligned with that compiled bound;
    // application readers never use this storage.
    static constexpr std::size_t kAdminCdrCapacity = 256U;
    std::array<std::byte,kAdminCdrCapacity> admin_buffer_{};
    // NEW
    dds::LivelinessChangedCallback liveliness_callback_{nullptr};
    void* liveliness_user_ctx_{nullptr};
    dds_gateway::ddsd::CallbackDrain callback_drain_;
    // Later:
    // dds_entity_t reader_;
};

} // namespace dds::cyclonedds

#endif  // DDS_GATEWAY_DDSD_DDS_ADAPTER_CYCLONEDDS_CYCLONEDDSDATAREADER_H
