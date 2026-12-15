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
#include "score/dds_gateway/include/ddsd/admin/AdminTopicBuilder.h"

#include "score/dds_gateway/include/ddsd/admin/AdminTopicSchema.h"
#include "score/dds_gateway/include/ddsd/dds/IDdsParticipant.h"
#include "score/dds_gateway/include/ddsd/dds/IDdsPublisher.h"
#include "score/dds_gateway/include/ddsd/dds/IDdsSubscriber.h"
#include "score/dds_gateway/include/types/DynamicType.h"
#include "score/json/json_parser.h"
#include "score/mw/log/logging.h"

#include <algorithm>
#include <string>
#include <string_view>
#include <utility>

namespace dds_gateway::ddsd::admin
{

namespace
{

/**
 * @brief Parses and compiles the Admin Topic schema string into a DDS dynamic type.
 *
 * This compilation happens only once during process lifetime, making it thread-safe.
 * @return The parsed dynamic data type for admin topics.
 */
score::Result<const dds::IDataType*> GetAdminTopicDataType()
{
    static const score::Result<std::unique_ptr<dds_gateway::dds::DynamicType>> kAdminType = []()
        -> score::Result<std::unique_ptr<dds_gateway::dds::DynamicType>> {
        score::json::JsonParser json_parser;
        auto parse_result = json_parser.FromBuffer(std::string{kAdminTopicSchemaJson});
        if (!parse_result.has_value())
        {
            score::mw::log::LogError() << "[ddsd][admin] Failed to parse built-in Admin Topic schema JSON: "
                                        << parse_result.error().Message();
            return score::Result<std::unique_ptr<dds_gateway::dds::DynamicType>>(
                score::MakeUnexpected(dds::DdsGwError::BadParameter));
        }

        auto obj_res = parse_result.value().As<score::json::Object>();
        if (!obj_res.has_value()) {
            score::mw::log::LogError() << "[ddsd][admin] Built-in Admin Topic schema JSON root is not an object.";
            return score::Result<std::unique_ptr<dds_gateway::dds::DynamicType>>(
                score::MakeUnexpected(dds::DdsGwError::BadParameter));
        }
        const auto& obj = obj_res->get();

        std::string id = "AdminTopic";
        if (obj.count("id")) {
            if (auto id_res = obj.at("id").As<std::string>(); id_res.has_value()) {
                id = id_res.value();
            }
        }

        std::string dds_name = "dds_gateway::admin::AdminTopicSample";
        if (obj.count("dds_type_name")) {
            if (auto dds_res = obj.at("dds_type_name").As<std::string>(); dds_res.has_value()) {
                dds_name = dds_res.value();
            }
        }

        std::vector<dds_gateway::dds::DynamicMember> members;
        if (obj.count("typeDefinition")) {
            if (auto list_res = obj.at("typeDefinition").As<score::json::List>(); list_res.has_value()) {
                uint32_t current_id = 0;
                for (const auto& item : list_res->get()) {
                    if (auto m_obj_res = item.As<score::json::Object>(); m_obj_res.has_value()) {
                        const auto& m_obj = m_obj_res->get();
                        dds_gateway::dds::DynamicMember dm{};
                        dm.member_id = current_id++;
                        if (m_obj.count("name")) {
                            if (auto name_res = m_obj.at("name").As<std::string>(); name_res.has_value()) {
                                dm.name = name_res.value();
                            }
                        }
                        if (m_obj.count("kind")) {
                            if (auto kind_res = m_obj.at("kind").As<std::string>(); kind_res.has_value()) {
                                const auto& k = kind_res.value().get();
                                if (k == "uint16") dm.kind = dds_gateway::dds::DataTypeKind::kUint16;
                                else if (k == "uint32") dm.kind = dds_gateway::dds::DataTypeKind::kUint32;
                                else if (k == "uint8") dm.kind = dds_gateway::dds::DataTypeKind::kUint8;
                                else if (k == "string") dm.kind = dds_gateway::dds::DataTypeKind::kString;
                                else if (k == "int16") dm.kind = dds_gateway::dds::DataTypeKind::kInt16;
                                else if (k == "int32") dm.kind = dds_gateway::dds::DataTypeKind::kInt32;
                                else if (k == "int8") dm.kind = dds_gateway::dds::DataTypeKind::kInt8;
                                else if (k == "bool") dm.kind = dds_gateway::dds::DataTypeKind::kBool;
                            }
                        }
                        if (m_obj.count("maxLength")) {
                            dm.max_length = m_obj.at("maxLength").As<uint32_t>().value_or(0);
                        }
                        members.push_back(std::move(dm));
                    }
                }
            }
        }

        dds_gateway::dds::TypeSizeBounds bounds{};
        bounds.supports_xcdr1 = true;
        bounds.supports_xcdr2 = true;
        bounds.max_xcdr1_bytes = 256;
        bounds.max_xcdr2_bytes = 256;

        return std::make_unique<dds_gateway::dds::DynamicType>(
            id,
            id,
            dds_name,
            dds_gateway::dds::DataRepresentation::kXcdr1,
            1,
            std::move(members),
            bounds);
    }();

    if (!kAdminType.has_value())
    {
        score::mw::log::LogError() << "[ddsd][admin] Failed to build Admin Topic data type from built-in schema.";
        return score::Unexpected(kAdminType.error());
    }

    return kAdminType.value().get();
}

/**
 * @brief Looks up explicit service discovery definitions specific to a given domain.
 *
 * @param admin_topics Sorted vector of configurations to search within.
 * @param domain_id Expected domain ID.
 * @return A pointer to matching AdminTopicInfo or nullptr if none exists.
 */
const dds_gateway::config::AdminTopicInfo* FindAdminTopicInfo(
    const std::vector<dds_gateway::config::AdminTopicInfo>& admin_topics, uint32_t domain_id)
{
    const auto it = std::lower_bound(
        admin_topics.begin(), admin_topics.end(), domain_id,
        [](const dds_gateway::config::AdminTopicInfo& info, uint32_t id) { return info.domain_id < id; });

    if (it == admin_topics.end() || it->domain_id != domain_id)
    {
        return nullptr;
    }
    return &(*it);
}

/**
 * @brief Checks if any mwcom_to_dds routes are configured for a given DDS domain.
 */
bool DomainHasMwToDdsRoutes(const config::ParsedConfig& config, uint32_t domain_id)
{
    for (const auto& route : config.mwcom_to_dds_routes)
    {
        if (route.dds_dest.has_value())
        {
            for (uint32_t id : route.dds_dest->domain_ids)
            {
                if (id == domain_id)
                {
                    return true;
                }
            }
        }
    }
    return false;
}

/**
 * @brief Checks if any dds_to_mwcom routes are configured for a given DDS domain.
 */
bool DomainHasDdsToMwRoutes(const config::ParsedConfig& config, uint32_t domain_id)
{
    for (const auto& route : config.dds_to_mwcom_routes)
    {
        if (route.dds_source.has_value())
        {
            for (uint32_t id : route.dds_source->domain_ids)
            {
                if (id == domain_id)
                {
                    return true;
                }
            }
        }
    }
    return false;
}

} // namespace

/**
 * @brief Creates the admin topic, a data writer, and a data reader for a single domain.
 *
 * @param domains Active and populated map of built domains.
 * @param admin_config Structured context/configuration parameters for the requested Admin Topic.
 * @return A completely initialized AdminTopicContext object or error.
 */
score::Result<AdminTopicContext> Create(DomainMap& domains, const AdminTopicConfig& admin_config)
{
    auto domain_it = domains.find(admin_config.domain_id);
    if (domain_it == domains.end())
    {
        score::mw::log::LogError() << "[ddsd][admin] No domain context for Admin Topic domain "
                                    << admin_config.domain_id
                                    << " -- was BuildDomains() called with this domain_id in scope?";
        return score::MakeUnexpected(dds::DdsGwError::BadParameter);
    }
    DomainContext& domain = domain_it->second;

    auto admin_data_type_result = GetAdminTopicDataType();
    if (!admin_data_type_result.has_value())
    {
        return score::MakeUnexpected(dds::DdsGwError::DynamicTypeBuildFailed);
    }
    const dds::IDataType& admin_data_type = *admin_data_type_result.value();

    score::mw::log::LogInfo() << "[ddsd][admin] Creating Admin Topic '" << admin_config.topic_name
                               << "' on domain " << admin_config.domain_id
                               << " (liveliness_lease_ms=" << admin_config.liveliness_lease_duration_ms
                               << ", max_local=" << admin_config.max_local_service_instances
                               << ", max_remote=" << admin_config.max_remote_service_instances << ")";

    dds::TopicConfig topic_config{
        .name = admin_config.topic_name,
        .data_type = admin_data_type,
        .reliability = dds::ReliabilityQosPolicy::Reliable,
        .durability = dds::DurabilityQosPolicy::TransientLocal,
        .history = dds::HistoryQosPolicy{1},
        .liveliness = dds::LivelinessQosPolicy{dds::LivelinessQosKind::Automatic,
                                                admin_config.liveliness_lease_duration_ms},
        .resource_limits = dds::ResourceLimitsQosPolicy{
            /*max_samples=*/admin_config.max_local_service_instances,
            /*max_instances=*/admin_config.max_local_service_instances,
            /*max_samples_per_instance=*/1},
    };

    auto topic_result = domain.participant->create_topic(topic_config);
    if (!topic_result.has_value())
    {
        score::mw::log::LogError() << "[ddsd][admin] create_topic failed for Admin Topic '"
                                    << admin_config.topic_name << "'";
        return score::MakeUnexpected(dds::DdsGwError::TopicCreationFailed);
    }
    std::shared_ptr<dds::IDdsTopic> topic = std::move(topic_result).value();

    std::unique_ptr<dds::IDdsDataWriter> writer;
    if (admin_config.create_writer)
    {
        dds::DataWriterConfig writer_config{
            .reliability = dds::ReliabilityQosPolicy::Reliable,
            .durability = dds::DurabilityQosPolicy::TransientLocal,
            .history = dds::HistoryQosPolicy{1},
            .liveliness = dds::LivelinessQosPolicy{dds::LivelinessQosKind::Automatic,
                                                    admin_config.liveliness_lease_duration_ms},
            .resource_limits = dds::ResourceLimitsQosPolicy{
                /*max_samples=*/admin_config.max_local_service_instances,
                /*max_instances=*/admin_config.max_local_service_instances,
                /*max_samples_per_instance=*/1},
        };

        auto writer_result = domain.publisher->create_datawriter(topic, writer_config);
        if (!writer_result.has_value())
        {
            score::mw::log::LogError() << "[ddsd][admin] create_datawriter failed for Admin Topic '"
                                        << admin_config.topic_name << "'";
            return score::MakeUnexpected(dds::DdsGwError::WriterCreationFailed);
        }
        writer = std::move(writer_result).value();
    }

    std::unique_ptr<dds::IDdsDataReader> reader;
    if (admin_config.create_reader)
    {
        dds::DataReaderConfig reader_config{
            .reliability = dds::ReliabilityQosPolicy::Reliable,
            .durability = dds::DurabilityQosPolicy::TransientLocal,
            .history = dds::HistoryQosPolicy{1},
            .liveliness = dds::LivelinessQosPolicy{dds::LivelinessQosKind::Automatic,
                                                    admin_config.liveliness_lease_duration_ms},
            .resource_limits = dds::ResourceLimitsQosPolicy{
                /*max_samples=*/admin_config.max_remote_service_instances,
                /*max_instances=*/admin_config.max_remote_service_instances,
                /*max_samples_per_instance=*/1},
        };

        auto reader_result = domain.subscriber->create_datareader(topic, reader_config);
        if (!reader_result.has_value())
        {
            score::mw::log::LogError() << "[ddsd][admin] create_datareader failed for Admin Topic '"
                                        << admin_config.topic_name << "'";
            return score::MakeUnexpected(dds::DdsGwError::ReaderCreationFailed);
        }
        reader = std::move(reader_result).value();
    }

    if (writer != nullptr && reader != nullptr)
    {
        score::mw::log::LogInfo() << "[ddsd][admin] Admin Topic ready: '" << admin_config.topic_name
                                   << "' (domain " << admin_config.domain_id
                                   << ") -- Admin DataWriter and Admin DataReader created";
    }
    else if (writer != nullptr)
    {
        score::mw::log::LogInfo() << "[ddsd][admin] Admin Topic ready: '" << admin_config.topic_name
                                   << "' (domain " << admin_config.domain_id
                                   << ") -- Admin DataWriter created";
    }
    else if (reader != nullptr)
    {
        score::mw::log::LogInfo() << "[ddsd][admin] Admin Topic ready: '" << admin_config.topic_name
                                   << "' (domain " << admin_config.domain_id
                                   << ") -- Admin DataReader created";
    }
    else
    {
        score::mw::log::LogInfo() << "[ddsd][admin] Admin Topic ready: '" << admin_config.topic_name
                                   << "' (domain " << admin_config.domain_id
                                   << ") -- no endpoints created";
    }

    AdminTopicContext ctx;
    ctx.topic = std::move(topic);
    ctx.writer = std::move(writer);
    ctx.reader = std::move(reader);
    return ctx;
}

/**
 * @brief Creates admin topic contexts for all required configured unique domain IDs.
 *
 * Called dynamically based on whether Explicit Service Discovery is enabled.
 * @param domains Map of built domains.
 * @param config Top-level parsed config.
 * @return Populated mapping of domain IDs to AdminTopicContexts.
 */
score::Result<AdminTopicContextMap> CreateAll(DomainMap& domains, const config::ParsedConfig& config)
{
    AdminTopicContextMap contexts;

    if (!config.explicit_service_discovery.has_value() || !config.explicit_service_discovery->enabled)
    {
        score::mw::log::LogInfo() << "[ddsd][admin] explicitServiceDiscovery is disabled in configuration -- "
                                      "no Admin Topics will be created.";
        return contexts;
    }

    const bool has_any_routes = !config.mwcom_to_dds_routes.empty() || !config.dds_to_mwcom_routes.empty();

    for (uint32_t domain_id : config.unique_domain_ids)
    {
        const dds_gateway::config::AdminTopicInfo* admin_topic_info =
            FindAdminTopicInfo(config.explicit_service_discovery->admin_topics, domain_id);

        if (admin_topic_info == nullptr || admin_topic_info->admin_topic.empty())
        {
            score::mw::log::LogError() << "[ddsd][admin] No admin_topic configured for domain_id " << domain_id
                                        << " despite explicitServiceDiscovery being enabled.";
            return score::MakeUnexpected(dds::DdsGwError::BadParameter);
        }

        AdminTopicConfig admin_config;
        admin_config.topic_name = admin_topic_info->admin_topic;
        admin_config.domain_id = domain_id;
        admin_config.create_writer = has_any_routes ? DomainHasMwToDdsRoutes(config, domain_id) : true;
        admin_config.create_reader = has_any_routes ? DomainHasDdsToMwRoutes(config, domain_id) : true;

        auto context_result = Create(domains, admin_config);
        if (!context_result.has_value())
        {
            score::mw::log::LogError() << "[ddsd][admin] Failed to create Admin Topic for domain_id " << domain_id
                                        << ": " << context_result.error().Message();
            return score::MakeUnexpected(dds::DdsGwError::Error);
        }

        contexts.emplace(domain_id, std::move(context_result).value());
    }

    score::mw::log::LogInfo() << "[ddsd][admin] Created " << contexts.size()
                               << " Admin Topic(s), one per configured domain.";
    return contexts;
}

} // namespace dds_gateway::ddsd::admin
