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

#ifndef DDSGATEWAY_COMMUNICATION_DDS_CYCLONEDDSTOPIC_H
#define DDSGATEWAY_COMMUNICATION_DDS_CYCLONEDDSTOPIC_H

#include "score/dds_gateway/include/ddsd/dds/IDataType.h"
#include "score/dds_gateway/include/ddsd/dds/IDdsTopic.h"
#include "score/dds_gateway/include/ddsd/dds/IDdsParticipant.h"
#include "score/result/result.h"
#include "score/dds_gateway/include/ddsd/dds/adapter/cyclonedds/CycloneDdsParticipant.h"
#include <string_view>
#include <string>
#include <memory> 

extern "C" {
#include "dds/dds.h"
#include "dds/ddsi/ddsi_sertype.h"
#include "dds/ddsi/ddsi_serdata.h"
}

namespace dds::cyclonedds
{

class CycloneDdsTopic : public IDdsTopic
{
public:
    CycloneDdsTopic(
        std::shared_ptr<ParticipantAnchor> anchor,
        std::string_view topic_name,
        const IDataType& data_type,
        dds_dynamic_type_t dynamic_type,
        dds_typeinfo_t* type_info,
        dds_topic_descriptor_t* topic_descriptor,
        dds_entity_t topic_handle,
        const struct ddsi_sertype* sertype);

    ~CycloneDdsTopic() override;

    // Delete copy and move semantics
    CycloneDdsTopic(const CycloneDdsTopic&) = delete;
    CycloneDdsTopic& operator=(const CycloneDdsTopic&) = delete;
    CycloneDdsTopic(CycloneDdsTopic&&) = delete;
    CycloneDdsTopic& operator=(CycloneDdsTopic&&) = delete;
    
    // Initialization helper methods
    static score::Result<dds_dynamic_type_t> 
    build_dynamic_type(dds_entity_t participant, const IDataType& data_type);

    static score::Result<dds_typeinfo_t*> 
    register_dynamic_type(dds_dynamic_type_t& dynamic_type);

    static score::Result<dds_topic_descriptor_t*> 
    create_topic_descriptor(dds_entity_t participant, dds_typeinfo_t* type_info);

    static score::Result<dds_entity_t> 
    create_topic_entity(
        dds_entity_t participant,
        dds_topic_descriptor_t* descriptor,
        const dds::TopicConfig& config);

    static score::Result<const struct ddsi_sertype*> 
    get_entity_sertype(dds_entity_t topic_handle);

    // IDdsTopic interface
    const std::string_view& get_name() const override;

    // CycloneDDS-specific accessors
    dds_entity_t get_handle() const noexcept;
    const struct ddsi_sertype* get_sertype() const noexcept;
    const IDataType& get_data_type() const noexcept;

private:
    std::shared_ptr<ParticipantAnchor> anchor_;
    std::string owned_topic_name_;
    std::string_view m_topic_name_;
    const IDataType& m_data_type_;
    dds_dynamic_type_t m_dynamic_type_;
    dds_typeinfo_t* m_type_info_;
    dds_topic_descriptor_t* m_topic_descriptor_;
    dds_entity_t m_topic_handle_;
    const struct ddsi_sertype* m_sertype_;
    bool m_owns_dynamic_type_;
};

} // namespace dds::cyclonedds

#endif // DDSGATEWAY_COMMUNICATION_DDS_CYCLONEDDSTOPIC_H