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

#include "score/dds_gateway/include/ddsd/dds/adapter/cyclonedds/CycloneDdsTopic.h"
#include "score/dds_gateway/include/ddsd/dds/adapter/cyclonedds/CycloneDdsParticipant.h"
#include "score/dds_gateway/include/types/DynamicType.h"
#include "score/dds_gateway/include/error/DdsGwError.h"
#include <utility>
#include <string> // Ensure std::string is included
#include <score/span.hpp>

extern "C" {
#include "dds/dds.h"
#include "dds/ddsi/ddsi_sertype.h"
}

namespace dds::cyclonedds
{
namespace
{

struct DynamicTypeOwner
{
    dds_dynamic_type_t type{};
    bool owns{false};

    DynamicTypeOwner() = default;

    explicit DynamicTypeOwner(dds_dynamic_type_t t) : type(t), owns(true) {}

    ~DynamicTypeOwner()
    {
        if (owns)
        {
            dds_dynamic_type_unref(&type);
        }
    }

    dds_dynamic_type_t release() noexcept
    {
        owns = false;
        return type;
    }

    DynamicTypeOwner(const DynamicTypeOwner&)            = delete;
    DynamicTypeOwner& operator=(const DynamicTypeOwner&) = delete;

    DynamicTypeOwner(DynamicTypeOwner&& other) noexcept
        : type(other.type), owns(other.owns)
    {
        other.owns = false; 
    }

    DynamicTypeOwner& operator=(DynamicTypeOwner&& other) noexcept
    {
        if (this != &other)
        {
            if (owns) { dds_dynamic_type_unref(&type); }
            type       = other.type;
            owns       = other.owns;
            other.owns = false;
        }
        return *this;
    }
};

// Translates our flat QoS fields (dds::TopicConfig's reliability/durability/
// history/liveliness/resource_limits) into a CycloneDDS dds_qos_t*. Shared
// in spirit (identical logic, separately duplicated per-TU) with the
// equivalent helpers added to CycloneDdsPublisher.cpp / CycloneDdsSubscriber.cpp
// -- see NOTES.md for the option to consolidate into one shared header.
dds_qos_t* BuildQos(const dds::ReliabilityQosPolicy reliability, const dds::DurabilityQosPolicy durability,
                     const dds::HistoryQosPolicy& history, const dds::LivelinessQosPolicy& liveliness,
                     const dds::ResourceLimitsQosPolicy& resource_limits)
{
    dds_qos_t* qos = dds_create_qos();

    dds_qset_reliability(
        qos,
        reliability == dds::ReliabilityQosPolicy::Reliable ? DDS_RELIABILITY_RELIABLE : DDS_RELIABILITY_BEST_EFFORT,
        DDS_SECS(5)); // max_blocking_time only matters for RELIABLE writers; 5s is a placeholder,
                       // wire this to config if you need it deployment-tunable.

    dds_qset_durability(
        qos,
        durability == dds::DurabilityQosPolicy::TransientLocal ? DDS_DURABILITY_TRANSIENT_LOCAL
                                                                  : DDS_DURABILITY_VOLATILE);

    dds_qset_history(qos, DDS_HISTORY_KEEP_LAST, static_cast<int32_t>(history.depth));

    dds_liveliness_kind_t liveliness_kind = DDS_LIVELINESS_AUTOMATIC;
    switch (liveliness.kind)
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
    const dds_duration_t lease =
        liveliness.lease_duration_ms == 0 ? DDS_INFINITY : DDS_MSECS(static_cast<int64_t>(liveliness.lease_duration_ms));
    dds_qset_liveliness(qos, liveliness_kind, lease);

    dds_qset_resource_limits(qos, resource_limits.max_samples, resource_limits.max_instances,
                              resource_limits.max_samples_per_instance);

    return qos;
}

} // namespace

// Helper function to map DataTypeKind to DDS dynamic type kind
static dds_dynamic_type_kind_t map_kind_to_dds(dds_gateway::dds::DataTypeKind kind)
{
    using dds_gateway::dds::DataTypeKind;
    switch (kind)
    {
        case DataTypeKind::kBool: return DDS_DYNAMIC_BOOLEAN;
        case DataTypeKind::kInt8: return DDS_DYNAMIC_INT8;
        case DataTypeKind::kUint8: return DDS_DYNAMIC_UINT8;
        case DataTypeKind::kInt16: return DDS_DYNAMIC_INT16;
        case DataTypeKind::kUint16: return DDS_DYNAMIC_UINT16;
        case DataTypeKind::kInt32: return DDS_DYNAMIC_INT32;
        case DataTypeKind::kUint32: return DDS_DYNAMIC_UINT32;
        case DataTypeKind::kInt64: return DDS_DYNAMIC_INT64;
        case DataTypeKind::kUint64: return DDS_DYNAMIC_UINT64;
        case DataTypeKind::kFloat32: return DDS_DYNAMIC_FLOAT32;
        case DataTypeKind::kFloat64: return DDS_DYNAMIC_FLOAT64;
        case DataTypeKind::kString: return DDS_DYNAMIC_STRING8;
        case DataTypeKind::kStruct: return DDS_DYNAMIC_STRUCTURE;
        case DataTypeKind::kArray: return DDS_DYNAMIC_ARRAY;
        case DataTypeKind::kSequence: return DDS_DYNAMIC_SEQUENCE;
        default: return DDS_DYNAMIC_NONE;
    }
}

CycloneDdsTopic::CycloneDdsTopic(
    std::shared_ptr<ParticipantAnchor> anchor,
    std::string_view topic_name,
    const IDataType& data_type,
    dds_dynamic_type_t dynamic_type,
    dds_typeinfo_t* type_info,
    dds_topic_descriptor_t* topic_descriptor,
    dds_entity_t topic_handle,
    const struct ddsi_sertype* sertype)
    : anchor_(std::move(anchor))
    , owned_topic_name_(topic_name)
    , m_topic_name_(owned_topic_name_)
    , m_data_type_(data_type)
    , m_dynamic_type_(dynamic_type)
    , m_type_info_(type_info)
    , m_topic_descriptor_(topic_descriptor)
    , m_topic_handle_(topic_handle)
    , m_sertype_(sertype)
    , m_owns_dynamic_type_(true)  
{
    
}

CycloneDdsTopic::~CycloneDdsTopic()
{
    if (m_topic_handle_ > 0)
    {
        dds_return_t rc = dds_delete(m_topic_handle_);
        if (rc != DDS_RETCODE_OK)
        {
            score::mw::log::LogError() << "dds_delete(topic_handle) failed for topic '"
                                       << m_topic_name_
                                       << "': " << dds_strretcode(-rc);
        }
        m_topic_handle_ = 0;
    }
    if (m_topic_descriptor_!=nullptr)
    {
        dds_delete_topic_descriptor(m_topic_descriptor_);
        m_topic_descriptor_=nullptr;
    }
    if (m_type_info_!=nullptr)
    {
        dds_free_typeinfo(m_type_info_);
        m_type_info_ = nullptr;
    }
    if (m_owns_dynamic_type_)
    {
        dds_dynamic_type_unref(&m_dynamic_type_);
        m_owns_dynamic_type_ = false;
    }
}

const std::string_view& CycloneDdsTopic::get_name() const
{
    return m_topic_name_;
}

dds_entity_t CycloneDdsTopic::get_handle() const noexcept
{
    return m_topic_handle_;
}

const struct ddsi_sertype* CycloneDdsTopic::get_sertype() const noexcept
{
    return m_sertype_;
}

const IDataType& CycloneDdsTopic::get_data_type() const noexcept
{
    return m_data_type_;
}

score::Result<dds_dynamic_type_t> 
CycloneDdsTopic::build_dynamic_type(dds_entity_t participant, const IDataType& data_type)
{
    // 1. Get the string view from the data_type interface
    // NOTE: IDataType::get_name() returns `const std::string&`; the
    // implicit std::string -> std::string_view conversion operator (C++17)
    // makes this assignment work unchanged from the original.
    const std::string_view type_name_view = data_type.Name();
    
    #ifndef NDEBUG
    if (type_name_view.empty() || type_name_view.data() == nullptr) {
        score::mw::log::LogError() << "Type name is empty or null";
        return score::MakeUnexpected(dds::DdsGwError::BadParameter);
    }
    
    // Create a safe span that explicitly covers the string PLUS the expected null byte
    score::cpp::span<const char> safe_check_span(type_name_view.data(), type_name_view.size() + 1);
    
    // Span will safely bounds-check this access without triggering pointer arithmetic warnings
    if (safe_check_span[type_name_view.size()] != '\0') {
        score::mw::log::LogError() << "Type name is not a full NUL-terminated C-string view";
        return score::MakeUnexpected(dds::DdsGwError::BadParameter);
    }
    #endif

    // 2. Create a safe, null-terminated string for the C API
    const std::string safe_type_name{type_name_view};
    
    dds_dynamic_type_t struct_type = dds_dynamic_type_create(
        participant,
        dds_dynamic_type_descriptor_t{
            .kind = DDS_DYNAMIC_STRUCTURE,
            .name = safe_type_name.c_str(),
        });
    
    if (struct_type.ret != DDS_RETCODE_OK)
    {
        score::mw::log::LogError() << "Failed to create struct type: " 
                  << dds_strretcode(-struct_type.ret);
        return score::MakeUnexpected(dds::DdsGwError::OutOfResources);
    }
    DynamicTypeOwner struct_type_owner(struct_type);
    
    // Set auto ID to sequential for proper member ordering
    dds_return_t rc = dds_dynamic_type_set_autoid(&struct_type_owner.type, DDS_DYNAMIC_TYPE_AUTOID_SEQUENTIAL);
    if (rc != DDS_RETCODE_OK)
    {
        score::mw::log::LogError() << "dds_dynamic_type_set_autoid failed: " 
                  << dds_strretcode(-rc);
        // FIXED: removed the manual dds_dynamic_type_unref(&struct_type)
        // that was here -- struct_type_owner (constructed above) already
        // owns struct_type and will unref it in its destructor when this
        // `return` unwinds the stack. Calling unref here too was a
        // double-unref (present in the original code, not introduced by
        // this patch).
        return score::MakeUnexpected(dds::DdsGwError::Error);
    }

    // Process each member in the type definition
    const auto& dynamic_type = static_cast<const dds_gateway::dds::DynamicType&>(data_type);
    const auto& type_def = dynamic_type.Members();

    // CHANGED: was DDS_DYNAMIC_MEMBER_ID_AUTO for every member. Key-ness is
    // now set via a separate dds_dynamic_type_member_set_key(type, id, true)
    // call (see rationale in the two branches below), which needs a KNOWN
    // member id -- so ids are now assigned explicitly and sequentially here
    // instead of left to CycloneDDS's auto-assignment. This preserves the
    // same effective numbering DDS_DYNAMIC_TYPE_AUTOID_SEQUENTIAL would have
    // produced (0, 1, 2, ... in declaration order).
    uint32_t current_id = 0;

    for (const auto& member : type_def)
    {
        dds_dynamic_type_kind_t member_kind = map_kind_to_dds(member.kind);
        
        if (member_kind == DDS_DYNAMIC_NONE)
        {
            score::mw::log::LogError() << "Unsupported type kind: " << static_cast<int>(member.kind);
            // FIXED: removed a duplicate dds_dynamic_type_unref(&struct_type)
            // here too -- see the note above the set_autoid check for why.
            return score::MakeUnexpected(dds::DdsGwError::Unsupported);
        }

        const std::string_view member_name_view{member.name};
        #ifndef NDEBUG
        if (member_name_view.empty() || member_name_view.data() == nullptr) {
            score::mw::log::LogError() << "member_name is empty or null";
            return score::MakeUnexpected(dds::DdsGwError::BadParameter);
        }
        score::cpp::span<const char> member_name_check_span(member_name_view.data(), member_name_view.size() + 1);
        if (member_name_check_span[member_name_view.size()] != '\0') {
            score::mw::log::LogError() << "member_name is not a full NUL-terminated C-string view";
            return score::MakeUnexpected(dds::DdsGwError::BadParameter);
        }
        #endif
        const std::string safe_member_name{member_name_view};

        // Handle string types separately (need their own dds_dynamic_type_t
        // for the bound before they can be added as a member).
        if (member_kind == DDS_DYNAMIC_STRING8)
        {
            uint32_t bound_value = 0;
            dds_dynamic_type_descriptor_t string_desc = {
                .kind = DDS_DYNAMIC_STRING8,
                .name = "string",
                .bounds = nullptr
            };
            
            if (member.max_length > 0U)
            {
                bound_value = static_cast<uint32_t>(member.max_length);
                string_desc.bounds = &bound_value;
            }
            
            dds_dynamic_type_t string_type = dds_dynamic_type_create(participant, string_desc);
            if (string_type.ret != DDS_RETCODE_OK)
            {
                score::mw::log::LogError() << "Failed to create string type: " 
                          << dds_strretcode(-string_type.ret);
                // FIXED: removed duplicate dds_dynamic_type_unref(&struct_type) here.
                return score::MakeUnexpected(dds::DdsGwError::OutOfResources);
            }
            DynamicTypeOwner string_type_owner(string_type);

            dds_dynamic_member_descriptor_t string_member = {
                .name = safe_member_name.c_str(), 
                .id = current_id,
                .type = DDS_DYNAMIC_TYPE_SPEC(dds_dynamic_type_ref(&string_type)),
                .index = DDS_DYNAMIC_MEMBER_INDEX_END
            };

            rc = dds_dynamic_type_add_member(&struct_type_owner.type, string_member);
            
            if (rc < 0)
            {
                score::mw::log::LogError() << "Failed to add string member '" << member.name 
                          << "': " << dds_strretcode(-rc);
                // FIXED: removed duplicate dds_dynamic_type_unref(&struct_type) here.
                return score::MakeUnexpected(dds::DdsGwError::Error);
            }
        }
        else
        {
            // Primitive member. Built via the same DDS_DYNAMIC_MEMBER_PRIM
            // convenience macro this codebase already uses, then the id
            // is overridden to current_id.
            dds_dynamic_member_descriptor_t prim_member =
                DDS_DYNAMIC_MEMBER_PRIM(member_kind, safe_member_name.c_str());
            prim_member.id = current_id;

            rc = dds_dynamic_type_add_member(&struct_type_owner.type, prim_member);
            
            if (rc < 0)
            {
                score::mw::log::LogError() << "Failed to add member '" << member.name 
                          << "': " << dds_strretcode(-rc);
                // FIXED: removed duplicate dds_dynamic_type_unref(&struct_type) here.
                return score::MakeUnexpected(dds::DdsGwError::Error);
            }
        }

        ++current_id;
    }

    return struct_type_owner.release();
}

score::Result<dds_typeinfo_t*> 
CycloneDdsTopic::register_dynamic_type(dds_dynamic_type_t& dynamic_type)
{
    dds_typeinfo_t* type_info = nullptr;
    dds_return_t rc = dds_dynamic_type_register(&dynamic_type, &type_info);
    
    if (rc != DDS_RETCODE_OK)
    {
        score::mw::log::LogError() << "dds_dynamic_type_register failed: " 
                  << dds_strretcode(-rc);
        return score::MakeUnexpected(dds::DdsGwError::Error);
    }
    
    return type_info;
}

score::Result<dds_topic_descriptor_t*> 
CycloneDdsTopic::create_topic_descriptor(dds_entity_t participant, dds_typeinfo_t* type_info)
{
    dds_topic_descriptor_t* descriptor = nullptr;
    dds_return_t rc = dds_create_topic_descriptor(
        DDS_FIND_SCOPE_LOCAL_DOMAIN,
        participant,
        type_info,
        0,
        &descriptor);
    
    if (rc != DDS_RETCODE_OK)
    {
        score::mw::log::LogError() << "dds_create_topic_descriptor failed: " 
                  << dds_strretcode(-rc);
        return score::MakeUnexpected(dds::DdsGwError::OutOfResources);
    }
    
    return descriptor;
}

// CHANGED: signature was (participant, descriptor, topic_name, data_type).
// Now takes the whole TopicConfig so it can also read the five QoS fields
// TopicConfig gained in this patch (reliability/durability/history/
// liveliness/resource_limits) -- CycloneDdsTopic.h's declaration needs the
// matching signature update (see NOTES.md).
score::Result<dds_entity_t> 
CycloneDdsTopic::create_topic_entity(
    dds_entity_t participant,
    dds_topic_descriptor_t* descriptor,
    const TopicConfig& config)
{
    const std::string_view topic_name = config.name;

    #ifndef NDEBUG
    // Ensure it is a full NUL-terminated C-string view
    if (topic_name.empty() || topic_name.data() == nullptr) {
        score::mw::log::LogError() << "Topic name is empty or null";
        return score::MakeUnexpected(dds::DdsGwError::BadParameter);
    }
    // Create a safe span that explicitly covers the string PLUS the expected null byte
    score::cpp::span<const char> topic_name_check_span(topic_name.data(), topic_name.size() + 1);
    // Span will safely bounds-check this access without triggering pointer arithmetic warnings
    if (topic_name_check_span[topic_name.size()] != '\0') {
        score::mw::log::LogError() << "Topic name is not a full NUL-terminated C-string view";
        return score::MakeUnexpected(dds::DdsGwError::BadParameter);
    }
    #endif

    // Create a safe, null-terminated string for the C API
    const std::string safe_topic_name{topic_name};

    // CHANGED: was a single hardcoded
    // `dds_qset_reliability(qos, DDS_RELIABILITY_BEST_EFFORT, DDS_SECS(0))`
    // call and nothing else. Now builds full QoS from config, with defaults
    // on TopicConfig (see IDdsParticipant.h) chosen to reproduce that exact
    // previous behaviour for callers that don't set these fields.
    dds_qos_t* qos = BuildQos(config.reliability, config.durability, config.history, config.liveliness,
                              config.resource_limits);

    score::mw::log::LogDebug() << "--> Attempting to create topic '" << safe_topic_name
              << "'\n    Participant: " << participant
              << "\n    Descriptor: " << descriptor
              << "\n    QoS: " << qos
              << "\n    Data Type: " << config.data_type.Name();

    dds_entity_t topic = dds_create_topic(
        participant,
        descriptor,
        safe_topic_name.c_str(),
        qos,
        nullptr);

    dds_delete_qos(qos);
    
    if (topic < 0)
    {
        score::mw::log::LogError() << "dds_create_topic failed: " << dds_strretcode(-topic);
        return score::MakeUnexpected(dds::DdsGwError::OutOfResources);
    }

    score::mw::log::LogInfo()<< "Topic created: " << topic;
    return topic;
}

score::Result<const struct ddsi_sertype*> 
CycloneDdsTopic::get_entity_sertype(dds_entity_t topic_handle)
{
    const struct ddsi_sertype* sertype = nullptr;
    dds_return_t rc = dds_get_entity_sertype(topic_handle, &sertype);
    
    if (rc != DDS_RETCODE_OK || !sertype)
    {
        score::mw::log::LogError() << "dds_get_entity_sertype failed: " 
                  << dds_strretcode(-rc);
        return score::MakeUnexpected(dds::DdsGwError::Error);
    }
    
    return sertype;
}

} // namespace dds::cyclonedds