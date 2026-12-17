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
#include "score/dds_gateway/include/ddsd/DdsdTopology.h"

#include "score/dds_gateway/include/error/DdsGwError.h"
#include "score/mw/log/logging.h"

namespace dds_gateway::ddsd {

/**
 * @brief Generates a unique key string for a domain ID and topic name combination.
 *
 * @param domain_id The DDS domain ID.
 * @param topic_name The name of the topic.
 * @return A formatted key string.
 */
std::string TopicKey(uint32_t domain_id, std::string_view topic_name) {
    return std::to_string(domain_id) + "/" + std::string(topic_name);
}

/**
 * @brief Instantiates participants, publishers, and subscribers for all configured domains.
 *
 * @param config Parsed configuration detailing required domains.
 * @param dds_stack DDS stack interface for entity creation.
 * @return A map linking domain IDs to their respective contexts, or error.
 */
score::Result<DomainMap> BuildDomains(const config::ParsedConfig& config, dds::IDdsStack& dds_stack) {
    DomainMap domains;
    for (uint32_t domain_id : config.unique_domain_ids) {
        DomainContext ctx;
        ctx.domain_id = domain_id;

        auto participant_result = dds_stack.create_participant(dds::ParticipantConfig{domain_id});
        if (!participant_result.has_value()) {
            score::mw::log::LogError() << "[ddsd] create_participant failed for domain " << domain_id;
            return score::MakeUnexpected(dds::DdsGwError::ParticipantCreationFailed);
        }
        ctx.participant = std::move(participant_result).value();

        auto publisher_result = ctx.participant->create_publisher();
        if (!publisher_result.has_value()) {
            score::mw::log::LogError() << "[ddsd] create_publisher failed for domain " << domain_id;
            return score::MakeUnexpected(dds::DdsGwError::PublisherCreationFailed);
        }
        ctx.publisher = std::move(publisher_result).value();

        auto subscriber_result = ctx.participant->create_subscriber();
        if (!subscriber_result.has_value()) {
            score::mw::log::LogError() << "[ddsd] create_subscriber failed for domain " << domain_id;
            return score::MakeUnexpected(dds::DdsGwError::SubscriberCreationFailed);
        }
        ctx.subscriber = std::move(subscriber_result).value();

        score::mw::log::LogInfo() << "[ddsd] Domain " << domain_id << " ready (participant, publisher, subscriber)";
        domains.emplace(domain_id, std::move(ctx));
    }

    return domains;
}

namespace {
/**
 * @brief Ensures a topic is created only once per domain_id/topic_name pair.
 *
 * Checks if the topic exists; if not, builds and registers it within the provided TopicMap.
 * @param topics Modifiable map tracking created topics.
 * @param domains Map of built domains.
 * @param type_registry Registry detailing available data types.
 * @param domain_id Target domain ID.
 * @param topic_name Name of the topic.
 * @param data_type_id Identifier for the data type.
 * @return Ok if the topic is ensured, or error.
 */
score::Result<void> EnsureTopic(TopicMap& topics, DomainMap& domains, const dds_gateway::dds::TypeRegistry& type_registry,
                                uint32_t domain_id, std::string_view topic_name, std::string_view data_type_id) {
    const auto key = TopicKey(domain_id, topic_name);
    if (topics.count(key) > 0) {
        return {};
    }

    auto domain_it = domains.find(domain_id);
    if (domain_it == domains.end()) {
        score::mw::log::LogError() << "[ddsd] No participant built for domain " << domain_id
                                    << " (topic '" << topic_name << "')";
        return score::MakeUnexpected(dds::DdsGwError::BadParameter);
    }

    const auto* data_type = type_registry.Find(data_type_id);
    if (data_type == nullptr) {
        score::mw::log::LogError() << "[ddsd] Unknown data_type_id '" << data_type_id << "' for topic '"
                                    << topic_name << "'";
        return score::MakeUnexpected(dds::DdsGwError::BadParameter);
    }

    auto topic_result =
        domain_it->second.participant->create_topic(dds::TopicConfig{topic_name, *data_type});
    if (!topic_result.has_value()) {
        score::mw::log::LogError() << "[ddsd] create_topic failed for '" << topic_name << "' on domain "
                                    << domain_id;
        return score::MakeUnexpected(dds::DdsGwError::TopicCreationFailed);
    }

    topics.emplace(key, std::move(topic_result).value());
    score::mw::log::LogInfo() << "[ddsd] Topic ready: " << key;
    return {};
}
} // namespace

/**
 * @brief Builds all required DDS topics for both incoming and outgoing routes.
 *
 * @param config The parsed configuration detailing route endpoints.
 * @param domains Previously built map of domains.
 * @param type_registry Registry of type mappings for DDS topics.
 * @return The map of instantiated topics, or error.
 */
score::Result<TopicMap> BuildTopics(const config::ParsedConfig& config, DomainMap& domains,
                                    const dds_gateway::dds::TypeRegistry& type_registry) {
    TopicMap topics;

    // Receive-direction topics: one domain per route (ConfigParser only ever
    // pushes a single domain_id for a ddsToMwcomRoutes source).
    for (const auto& route : config.dds_to_mwcom_routes) {
        if (!route.dds_source.has_value() || route.dds_source->domain_ids.empty()) {
            score::mw::log::LogError() << "[ddsd] ddsToMwcomRoutes entry missing dds_source, skipping";
            continue;
        }
        if (route.dds_source->domain_ids.size() != 1U) {
            score::mw::log::LogError() << "[ddsd] ddsToMwcomRoutes entry has "
                                       << route.dds_source->domain_ids.size()
                                       << " domain IDs, expected exactly 1";
            return score::MakeUnexpected(dds::DdsGwError::BadParameter);
        }
        auto result = EnsureTopic(topics, domains, type_registry, route.dds_source->domain_ids.front(),
                                  route.dds_source->topic_name, route.data_type_id);
        if (!result.has_value()) {
            return score::MakeUnexpected(dds::DdsGwError::BadParameter);
        }
    }

    // Send-direction topics: potentially multiple domains per route (a
    // single mw::com source can fan out to more than one DDS domain).
    for (const auto& route : config.mwcom_to_dds_routes) {
        if (!route.dds_dest.has_value()) {
            score::mw::log::LogError() << "[ddsd] mwcomToDdsRoutes entry missing dds_dest, skipping";
            continue;
        }
        for (uint32_t domain_id : route.dds_dest->domain_ids) {
            auto result =
                EnsureTopic(topics, domains, type_registry, domain_id, route.dds_dest->topic_name, route.data_type_id);
            if (!result.has_value()) {
                return score::MakeUnexpected(dds::DdsGwError::BadParameter);
            }
        }
    }

    return topics;
}

} // namespace dds_gateway::ddsd
