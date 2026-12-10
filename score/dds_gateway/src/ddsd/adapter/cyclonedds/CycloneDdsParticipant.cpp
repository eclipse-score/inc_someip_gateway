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

#include "score/dds_gateway/include/ddsd/dds/adapter/cyclonedds/CycloneDdsParticipant.h"
#include "score/dds_gateway/include/ddsd/dds/adapter/cyclonedds/CycloneDdsPublisher.h"
#include "score/dds_gateway/include/ddsd/dds/adapter/cyclonedds/CycloneDdsSubscriber.h"
#include "score/dds_gateway/include/ddsd/dds/adapter/cyclonedds/CycloneDdsTopic.h"
#include "score/dds_gateway/include/error/DdsGwError.h"

#include <utility>

namespace dds::cyclonedds
{

namespace
{

struct DynamicTypeGuard
{
    dds_dynamic_type_t* type{nullptr};

    explicit DynamicTypeGuard(dds_dynamic_type_t& t) : type(&t) {}

    ~DynamicTypeGuard()
    {
        if (type != nullptr)
        {
            dds_dynamic_type_unref(type);
        }
    }

    void release() noexcept { type = nullptr; }

    DynamicTypeGuard(const DynamicTypeGuard&)            = delete;
    DynamicTypeGuard& operator=(const DynamicTypeGuard&) = delete;
    DynamicTypeGuard(DynamicTypeGuard&&)                 = delete;
    DynamicTypeGuard& operator=(DynamicTypeGuard&&)      = delete;
};

struct TypeInfoGuard
{
    dds_typeinfo_t* type_info{nullptr};

    explicit TypeInfoGuard(dds_typeinfo_t* ti) : type_info(ti) {}

    ~TypeInfoGuard()
    {
        if (type_info != nullptr)
        {
            dds_free_typeinfo(type_info);
        }
    }

    void release() noexcept { type_info = nullptr; }

    TypeInfoGuard(const TypeInfoGuard&)            = delete;
    TypeInfoGuard& operator=(const TypeInfoGuard&) = delete;
    TypeInfoGuard(TypeInfoGuard&&)                 = delete;
    TypeInfoGuard& operator=(TypeInfoGuard&&)      = delete;
};

struct TopicDescriptorGuard
{
    dds_topic_descriptor_t* descriptor{nullptr};

    explicit TopicDescriptorGuard(dds_topic_descriptor_t* d) : descriptor(d) {}

    ~TopicDescriptorGuard()
    {
        if (descriptor != nullptr)
        {
            dds_delete_topic_descriptor(descriptor);
        }
    }


    void release() noexcept { descriptor = nullptr; }

    TopicDescriptorGuard(const TopicDescriptorGuard&)            = delete;
    TopicDescriptorGuard& operator=(const TopicDescriptorGuard&) = delete;
    TopicDescriptorGuard(TopicDescriptorGuard&&)                 = delete;
    TopicDescriptorGuard& operator=(TopicDescriptorGuard&&)      = delete;
};

struct DdsEntityGuard
{
    dds_entity_t handle{0};

    explicit DdsEntityGuard(dds_entity_t h) : handle(h) {}

    ~DdsEntityGuard()
    {
        if (handle > 0)
        {
            dds_delete(handle);
        }
    }

    void release() noexcept { handle = 0; }

    DdsEntityGuard(const DdsEntityGuard&)            = delete;
    DdsEntityGuard& operator=(const DdsEntityGuard&) = delete;
    DdsEntityGuard(DdsEntityGuard&&)                 = delete;
    DdsEntityGuard& operator=(DdsEntityGuard&&)      = delete;
};

} // namespace

CycloneDdsParticipant::CycloneDdsParticipant(dds_entity_t participant_handle, uint32_t domain_id)
    : participant_anchor_(std::make_shared<ParticipantAnchor>(participant_handle)), domain_id_(domain_id)
{
    // Constructor is trivial - no fallible operations
}

score::Result<std::unique_ptr<IDdsPublisher>> CycloneDdsParticipant::create_publisher()
{
    score::mw::log::LogInfo() << "Creating DDS Publisher for domain " << domain_id_ << "...";

    dds_entity_t publisher_handle =
        dds_create_publisher(participant_anchor_->participant_handle, nullptr, nullptr);

    if (publisher_handle < 0)
    {
        score::mw::log::LogError() << "dds_create_publisher failed: "
                                   << dds_strretcode(-publisher_handle);
        return score::MakeUnexpected(dds::DdsGwError::PublisherCreationFailed,
                                                    "dds_create_publisher failed for domain: "
                                                        + std::to_string(domain_id_));
    }

    score::mw::log::LogInfo() << "Successfully created DDS Publisher '" << publisher_handle << "'";

    return std::unique_ptr<CycloneDdsPublisher>(
        new CycloneDdsPublisher(participant_anchor_, publisher_handle));
}

score::Result<std::unique_ptr<IDdsSubscriber>> CycloneDdsParticipant::create_subscriber()
{
    score::mw::log::LogInfo() << "Creating DDS Subscriber for domain " << domain_id_ << "...";

    dds_entity_t subscriber_handle =
        dds_create_subscriber(participant_anchor_->participant_handle, nullptr, nullptr);

    if (subscriber_handle < 0)
    {
        score::mw::log::LogError() << "dds_create_subscriber failed: "
                                   << dds_strretcode(-subscriber_handle);
       return score::MakeUnexpected(dds::DdsGwError::SubscriberCreationFailed,
                                                    "dds_create_subscriber failed for domain: "
                                                        + std::to_string(domain_id_));
    }

    score::mw::log::LogInfo() << "Successfully created DDS Subscriber '" << subscriber_handle << "'";

    return std::unique_ptr<CycloneDdsSubscriber>(
        new CycloneDdsSubscriber(participant_anchor_, subscriber_handle));
}

score::Result<std::shared_ptr<IDdsTopic>> CycloneDdsParticipant::create_topic(const TopicConfig& config)
{
    score::mw::log::LogDebug() << "Creating DDS Topic '" << config.name
                               << "' for domain " << domain_id_ << "...";

    if (registered_topic_names_.count(config.name) > 0)
    {
        score::mw::log::LogError() << "Topic '" << config.name
                                   << "' already exists in domain " << domain_id_
                                   << ". Duplicate topic names within the same domain are not allowed.";
        return score::MakeUnexpected(
            dds::DdsGwError::TopicAlreadyExists,
            "Topic '{config.name}' already registered in domain " + std::to_string(domain_id_));
    }

    auto dynamic_type_result =
        CycloneDdsTopic::build_dynamic_type(participant_anchor_->participant_handle, config.data_type);
    if (!dynamic_type_result)
    {
        score::mw::log::LogError() << "Failed to build dynamic type for topic '" << config.name << "'";
        return score::MakeUnexpected(dds::DdsGwError::DynamicTypeBuildFailed,
                                     "Failed to build dynamic type for topi: {config.name}");
    }
    dds_dynamic_type_t dynamic_type = dynamic_type_result.value();
    DynamicTypeGuard dynamic_type_guard(dynamic_type);

    auto type_info_result = CycloneDdsTopic::register_dynamic_type(dynamic_type);
    if (!type_info_result)
    {
        score::mw::log::LogError() << "Failed to register dynamic type for topic '" << config.name << "'";
        return score::MakeUnexpected(dds::DdsGwError::DynamicTypeRegistrationFailed,
                                     "Failed to register dynamic type for topic: {config.name}");
    }
    dds_typeinfo_t* type_info = type_info_result.value();
    TypeInfoGuard type_info_guard(type_info);
    
    auto descriptor_result =
        CycloneDdsTopic::create_topic_descriptor(participant_anchor_->participant_handle, type_info);
    if (!descriptor_result)
    {
        score::mw::log::LogError() << "Failed to create topic descriptor for topic '" << config.name << "'";
        return score::MakeUnexpected(dds::DdsGwError::DynamicTypeNotFound,
            "Failed to create topic descriptor for topic: {config.name}");
    }
    dds_topic_descriptor_t* descriptor = descriptor_result.value();
    TopicDescriptorGuard descriptor_guard(descriptor); 

    auto topic_handle_result = CycloneDdsTopic::create_topic_entity(
        participant_anchor_->participant_handle,
        descriptor,
        config);
    if (!topic_handle_result)
    {
        score::mw::log::LogError() << "Failed to create DDS topic entity for topic '" << config.name << "'";
        return score::MakeUnexpected(dds::DdsGwError::TopicCreationFailed,
            "Failed to create DDS topic entity for topic: {config.name}");
    }
    dds_entity_t topic_handle = topic_handle_result.value();
    DdsEntityGuard topic_handle_guard(topic_handle);

    auto sertype_result = CycloneDdsTopic::get_entity_sertype(topic_handle);
    if (!sertype_result)
    {
        score::mw::log::LogError() << "Failed to get sertype for topic '" << config.name << "'";
        return score::MakeUnexpected(
            dds::DdsGwError::TopicCreationFailed,
            "Failed to get sertype for topic: {config.name}");
    }
    const struct ddsi_sertype* sertype = sertype_result.value();

    dynamic_type_guard.release();
    type_info_guard.release();
    descriptor_guard.release();
    topic_handle_guard.release();

    registered_topic_names_.insert(config.name);

    score::mw::log::LogInfo() << "Successfully created DDS Topic '" << config.name
                              << "' in domain " << domain_id_;

    score::mw::log::LogDebug() << "=== Registered Topics for Domain " << domain_id_ << " ===";
    for (const auto& topic_name : registered_topic_names_)
    {
        score::mw::log::LogDebug() << "  - " << topic_name;
    }
    score::mw::log::LogDebug() << "=== Total: " << registered_topic_names_.size() << " topic(s) ===";

    return std::shared_ptr<CycloneDdsTopic>(new CycloneDdsTopic(participant_anchor_,
                                                                config.name,
                                                                config.data_type,
                                                                dynamic_type,
                                                                type_info,
                                                                descriptor,
                                                                topic_handle,
                                                                sertype));
}

// NEW (Explicit Service Discovery, point 3): see IDdsParticipant.h for the
// rationale. dds_get_guid works on any DDS entity handle; called here on
// the participant handle specifically, per SD-055's "participant GUID"
// wording (as opposed to a writer/reader/topic's own entity GUID).
score::Result<std::string> CycloneDdsParticipant::get_participant_guid() const
{
    dds_guid_t guid{};
    dds_return_t rc = dds_get_guid(participant_anchor_->participant_handle, &guid);
    if (rc != DDS_RETCODE_OK)
    {
        score::mw::log::LogError() << "dds_get_guid failed for participant (domain " << domain_id_
                                   << "): " << dds_strretcode(-rc);
        return score::MakeUnexpected(dds::DdsGwError::Error,
                                     "dds_get_guid failed for participant on domain "
                                         + std::to_string(domain_id_));
    }
 
    static constexpr char kHexDigits[] = "0123456789abcdef";
    std::string hex;
    hex.reserve(sizeof(guid.v) * 2);
    for (unsigned char byte : guid.v)
    {
        hex.push_back(kHexDigits[(byte >> 4) & 0x0F]);
        hex.push_back(kHexDigits[byte & 0x0F]);
    }
    return hex;
}
}
 // namespace dds::cyclonedds