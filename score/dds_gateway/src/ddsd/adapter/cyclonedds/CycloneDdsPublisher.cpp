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

#include "score/dds_gateway/include/ddsd/dds/adapter/cyclonedds/CycloneDdsPublisher.h"
#include "score/dds_gateway/include/ddsd/dds/adapter/cyclonedds/CycloneDdsDataWriter.h"
#include "score/dds_gateway/include/ddsd/dds/adapter/cyclonedds/CycloneDdsParticipant.h"
#include "score/dds_gateway/include/ddsd/dds/adapter/cyclonedds/CycloneDdsTopic.h"
#include "score/dds_gateway/include/error/DdsGwError.h"

#include <utility>

namespace dds::cyclonedds
{

namespace
{

// Same field-by-field translation as CycloneDdsTopic.cpp's BuildQos and
// CycloneDdsSubscriber.cpp's copy below -- duplicated per-TU rather than
// shared via a new header, to keep this patch's footprint to files you
// already have. See NOTES.md for the option to consolidate.
dds_qos_t* BuildQos(const DataWriterConfig& config)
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

CycloneDdsPublisher::CycloneDdsPublisher(std::shared_ptr<ParticipantAnchor> anchor,
                                         dds_entity_t publisher_handle)
    : anchor_(std::move(anchor))
    , publisher_handle_(publisher_handle)
{
    // Constructor is trivial
}

CycloneDdsPublisher::~CycloneDdsPublisher()
{
    if (publisher_handle_ >= 0)
    {
        dds_return_t status = dds_delete(publisher_handle_);
        if (status < 0)
        {
            score::mw::log::LogError() << "dds_delete failed for publisher: " 
                      << dds_strretcode(-status);
        }
    }
}

score::Result<std::unique_ptr<IDdsDataWriter>>
CycloneDdsPublisher::create_datawriter(
    std::shared_ptr<IDdsTopic> topic,
    const DataWriterConfig& config)
{
    auto cyclone_topic = std::static_pointer_cast<CycloneDdsTopic>(topic);
    if (!cyclone_topic)
    {
        return score::MakeUnexpected(dds::DdsGwError::BadParameter);
    }

    // CHANGED: was `dds_qos_t* qos = dds_create_qos();` (an empty QoS
    // object, i.e. CycloneDDS system defaults, regardless of what `config`
    // contained). Now actually reflects config.reliability/durability/
    // history/liveliness/resource_limits. Existing callers that
    // default-construct DataWriterConfig get Reliable/Volatile/KeepLast(1)
    // -- note DataWriterConfig's OWN default member initializers already
    // specified Reliable as the default before this patch; this patch
    // starts honoring that default rather than silently ignoring it. If
    // any existing route was relying on the previous silently-BestEffort-
    // in-practice behaviour, it now needs `config.reliability =
    // ReliabilityQosPolicy::BestEffort` set explicitly.
    dds_qos_t* qos = BuildQos(config);
    // TODO: Configure QoS from DataWriterConfig
    dds_entity_t writer_handle = dds_create_writer(
        publisher_handle_, cyclone_topic->get_handle(), qos, nullptr);
    dds_delete_qos(qos);
    
    if (writer_handle < 0)
    {
        score::mw::log::LogError() << "dds_create_writer failed: " 
                  << dds_strretcode(-writer_handle);
        return score::MakeUnexpected(dds::DdsGwError::WriterCreationFailed);
    }

    score::mw::log::LogInfo()<< "Successfully created DDS DataWriter";
    
    auto writer = std::make_unique<CycloneDdsDataWriter>(anchor_, writer_handle);
    return score::Result<std::unique_ptr<IDdsDataWriter>>(std::move(writer));
}

} // namespace dds::cyclonedds