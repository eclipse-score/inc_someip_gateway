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

#include "score/dds_gateway/include/ddsd/dds/adapter/cyclonedds/CycloneDdsSubscriber.h"
#include "score/dds_gateway/include/ddsd/dds/adapter/cyclonedds/CycloneDdsDataReader.h"
#include "score/dds_gateway/include/ddsd/dds/adapter/cyclonedds/CycloneDdsParticipant.h"
#include "score/dds_gateway/include/ddsd/dds/adapter/cyclonedds/CycloneDdsTopic.h"
#include "score/dds_gateway/include/error/DdsGwError.h"

#include <utility>
#include <string_view>

namespace dds::cyclonedds
{

namespace
{

// See CycloneDdsPublisher.cpp's BuildQos for the same rationale/note about
// sharing this instead of duplicating it.
dds_qos_t* BuildQos(const DataReaderConfig& config)
{
    dds_qos_t* qos = dds_create_qos();

    dds_qset_reliability(
        qos,
        config.reliability == dds::ReliabilityQosPolicy::Reliable ? DDS_RELIABILITY_RELIABLE
                                                                     : DDS_RELIABILITY_BEST_EFFORT,
        DDS_SECS(5));

    dds_qset_durability(
        qos,
        config.durability == dds::DurabilityQosPolicy::TransientLocal ? DDS_DURABILITY_TRANSIENT_LOCAL
                                                                         : DDS_DURABILITY_VOLATILE);

    dds_qset_history(qos, DDS_HISTORY_KEEP_LAST, static_cast<int32_t>(config.history.depth));

    dds_liveliness_kind_t liveliness_kind = DDS_LIVELINESS_AUTOMATIC;
    switch (config.liveliness.kind)
    {
        case dds::LivelinessQosKind::ManualByParticipant:
            liveliness_kind = DDS_LIVELINESS_MANUAL_BY_PARTICIPANT;
            break;
        case dds::LivelinessQosKind::ManualByTopic:
            liveliness_kind = DDS_LIVELINESS_MANUAL_BY_TOPIC;
            break;
        case dds::LivelinessQosKind::Automatic:
        default:
            liveliness_kind = DDS_LIVELINESS_AUTOMATIC;
            break;
    }
    const dds_duration_t lease = config.liveliness.lease_duration_ms == 0
                                      ? DDS_INFINITY
                                      : DDS_MSECS(static_cast<int64_t>(config.liveliness.lease_duration_ms));
    dds_qset_liveliness(qos, liveliness_kind, lease);

    dds_qset_resource_limits(qos, config.resource_limits.max_samples, config.resource_limits.max_instances,
                              config.resource_limits.max_samples_per_instance);

    return qos;
}

} // namespace
 
CycloneDdsSubscriber::CycloneDdsSubscriber(std::shared_ptr<ParticipantAnchor> anchor,
                                           dds_entity_t subscriber_handle)
    : anchor_(std::move(anchor))
    , subscriber_handle_(subscriber_handle)
{
    // Constructor is trivial
}

CycloneDdsSubscriber::~CycloneDdsSubscriber()
{
    if (subscriber_handle_ >= 0)
    {
        dds_return_t status = dds_delete(subscriber_handle_);
        if (status < 0)
        {
            score::mw::log::LogError() << "dds_delete failed for subscriber: " << std::string_view(dds_strretcode(-status));
        }
    }
}

score::Result<std::unique_ptr<IDdsDataReader>>
CycloneDdsSubscriber::create_datareader(
    std::shared_ptr<IDdsTopic> topic,
    const DataReaderConfig& config)
{
    auto cyclone_topic = std::static_pointer_cast<CycloneDdsTopic>(topic);
    if (!cyclone_topic)
    {
        return score::MakeUnexpected(dds::DdsGwError::BadParameter);
    }
    dds_qos_t* qos = BuildQos(config);
    // TODO: Use DataReaderConfig to create a dds_qos_t object
    dds_entity_t reader_handle = dds_create_reader(
        subscriber_handle_, cyclone_topic->get_handle(), qos, nullptr);
     dds_delete_qos(qos);
    
    if (reader_handle < 0)
    {
        score::mw::log::LogError() << "dds_create_reader failed: " << std::string_view(dds_strretcode(-reader_handle));
        return score::MakeUnexpected(dds::DdsGwError::ReaderCreationFailed);
    }

    score::mw::log::LogInfo() << "Successfully created DDS DataReader '" << reader_handle << "'";
    
    auto reader = std::make_unique<CycloneDdsDataReader>(anchor_, reader_handle);
    auto registered = anchor_->dispatcher->Register(*reader);
    if (!registered.has_value()) return score::Unexpected{registered.error()};
    return score::Result<std::unique_ptr<IDdsDataReader>>(std::move(reader));
}

} // namespace dds::cyclonedds