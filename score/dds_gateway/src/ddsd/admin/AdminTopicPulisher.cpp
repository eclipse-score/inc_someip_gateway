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
#include "score/dds_gateway/include/ddsd/admin/AdminTopicPublisher.h"

#include "score/dds_gateway/include/ddsd/admin/AdminTopicCodec.h"
#include "score/dds_gateway/include/ddsd/dds/IDdsParticipant.h"
#include "score/dds_gateway/include/error/DdsGwError.h"
#include "score/mw/log/logging.h"

#include <algorithm>
#include <chrono>

namespace dds_gateway::ddsd::admin
{

/**
 * @brief Constructs an AdminTopicPublisher.
 *
 * Builds the internal index mapping routes to their corresponding DDS domains.
 * @param config Parsed configuration containing routes.
 * @param domains Map of built domains.
 * @param admin_topic_contexts Map of admin topic contexts per domain.
 */
AdminTopicPublisher::AdminTopicPublisher(const config::ParsedConfig& config, DomainMap& domains,
                                          AdminTopicContextMap& admin_topic_contexts)
    : domains_(domains)
    , admin_topic_contexts_(admin_topic_contexts)
    , epoch_base_(static_cast<uint32_t>(std::chrono::duration_cast<std::chrono::seconds>(
                                             std::chrono::system_clock::now().time_since_epoch())
                                             .count()))
{
    for (const auto& route : config.mwcom_to_dds_routes)
    {
        if (!route.dds_dest.has_value())
        {
            continue;
        }
        const AdminTopicKey key{config.local_provider_id, route.service.service_id, route.service.instance_id};
        auto& domain_ids = route_domain_index_[key];
        for (uint32_t domain_id : route.dds_dest->domain_ids)
        {
            domain_ids.push_back(domain_id);
        }
    }

    score::mw::log::LogInfo() << "[ddsd][admin] AdminTopicPublisher indexed " << route_domain_index_.size()
                               << " (provider_id, service_id, instance_id) route(s) from mwcomToDdsRoutes, "
                               << "epoch_base=" << epoch_base_;
}

/**
 * @brief Looks up the admin topics matching a specific service/instance announcement.
 *
 * @param service_id The service ID of the announcement.
 * @param instance_id The instance ID of the announcement.
 * @param provider_id The provider ID of the announcement.
 * @return A vector of pointers to matching AdminTopicContexts.
 */
std::vector<AdminTopicContext*> AdminTopicPublisher::find_admin_topic(uint16_t service_id, uint16_t instance_id,
                                                                        uint16_t provider_id) const
{
    std::vector<AdminTopicContext*> contexts;

    const AdminTopicKey key{provider_id, service_id, instance_id};
    auto route_it = route_domain_index_.find(key);
    if (route_it == route_domain_index_.end())
    {
        score::mw::log::LogError() << "[ddsd][admin] find_admin_topic: no mwcomToDdsRoutes entry for provider_id="
                                    << provider_id << " service_id=" << service_id << " instance_id=" << instance_id;
        return contexts;
    }

    contexts.reserve(route_it->second.size());

    for (uint32_t domain_id : route_it->second)
    {
        auto ctx_it = admin_topic_contexts_.find(domain_id);
        if (ctx_it == admin_topic_contexts_.end())
        {
            score::mw::log::LogError() << "[ddsd][admin] find_admin_topic: no AdminTopicContext for domain_id "
                                        << domain_id << " (provider_id=" << provider_id
                                        << " service_id=" << service_id << " instance_id=" << instance_id << ")";
            continue;
        }
        contexts.push_back(&ctx_it->second);
    }

    return contexts;
}

/**
 * @brief Generates the next monotonic epoch counter for a specific admin topic key.
 *
 * Thread-safe generation of the epoch to prevent reordering issues upon restart.
 * @param key The admin topic key to generate an epoch for.
 * @return The generated epoch value.
 */
uint32_t AdminTopicPublisher::NextEpochFor(const AdminTopicKey& key)
{
    std::lock_guard<std::mutex> lock(epoch_mutex_);
    uint32_t& sequence = epoch_sequence_by_key_[key]; // value-initialized to 0 on first insert
    const uint32_t epoch = epoch_base_ + sequence;
    ++sequence;
    return epoch;
}

/**
 * @brief Serializes the availability payload for publishing.
 *
 * @param state The state (Available/Unavailable) to publish.
 * @param service_id The service ID being announced.
 * @param instance_id The instance ID being announced.
 * @param provider_id The provider ID being announced.
 * @return The CDR serialized byte payload.
 */
score::Result<std::vector<std::uint8_t>> AdminTopicPublisher::prepare_payload(AvailabilityState state,
                                                                                uint16_t service_id,
                                                                                uint16_t instance_id,
                                                                                uint16_t provider_id)
{
    const AdminTopicKey key{provider_id, service_id, instance_id};

    AdminTopicSample sample;
    sample.key = key;
    sample.state = state;
    sample.epoch = NextEpochFor(key);

    auto route_it = route_domain_index_.find(key);
    if (route_it != route_domain_index_.end() && !route_it->second.empty())
    {
        const uint32_t domain_id = route_it->second.front();
        auto domain_it = domains_.find(domain_id);
        if (domain_it != domains_.end() && domain_it->second.participant)
        {
            auto guid_result = domain_it->second.participant->get_participant_guid();
            if (guid_result.has_value())
            {
                sample.guid = guid_result.value();
            }
            else
            {
                score::mw::log::LogError() << "[ddsd][admin] get_participant_guid failed for domain " << domain_id
                                            << " -- leaving guid empty for this announcement";
            }
        }
    }
    else
    {
        score::mw::log::LogError() << "[ddsd][admin] prepare_payload: no mwcomToDdsRoutes entry for provider_id="
                                    << provider_id << " service_id=" << service_id << " instance_id=" << instance_id
                                    << " -- guid will be empty";
    }

    return EncodeAdminTopicSample(sample);
}

/**
 * @brief Writes the encoded payload directly to the DDS topic writer.
 *
 * @param admin_topic The topic context containing the data writer.
 * @param payload The raw encoded payload bytes.
 * @return Ok on success, error on failure.
 */
score::Result<void> AdminTopicPublisher::publish_payload_to_topic(AdminTopicContext& admin_topic,
                                                                    const std::vector<std::uint8_t>& payload)
{
    if (!admin_topic.writer)
    {
        return score::MakeUnexpected(dds::DdsGwError::BadParameter);
    }

    const dds::DdsStatus status = admin_topic.writer->write_cdr(payload.data(), payload.size());
    if (status != dds::DdsStatus::Ok)
    {
        score::mw::log::LogError() << "[ddsd][admin] write_cdr failed publishing Admin Topic sample";
        return score::MakeUnexpected(dds::DdsGwError::Error);
    }

    return {};
}

/**
 * @brief Evaluates and publishes a service availability event to all matched domains.
 *
 * @param service_id The service ID being published.
 * @param instance_id The instance ID being published.
 * @param provider_id The provider ID being published.
 * @param state The availability state to distribute.
 * @return Ok if successfully published to at least one domain.
 */
score::Result<void> AdminTopicPublisher::PublishAvailability(uint16_t service_id, uint16_t instance_id,
                                                               uint16_t provider_id, AvailabilityState state)
{
    auto contexts = find_admin_topic(service_id, instance_id, provider_id);
    if (contexts.empty())
    {
        return score::MakeUnexpected(dds::DdsGwError::BadParameter);
    }

    auto payload_result = prepare_payload(state, service_id, instance_id, provider_id);
    if (!payload_result.has_value())
    {
        score::mw::log::LogError() << "[ddsd][admin] PublishAvailability: prepare_payload failed for service_id="
                                    << service_id << " instance_id=" << instance_id;
        return score::MakeUnexpected(dds::DdsGwError::Error);
    }
    const auto& payload = payload_result.value();

    bool any_succeeded = false;
    for (auto* ctx : contexts)
    {
        auto publish_result = publish_payload_to_topic(*ctx, payload);
        if (!publish_result.has_value())
        {
            score::mw::log::LogError()
                << "[ddsd][admin] PublishAvailability: publish_payload_to_topic failed for service_id="
                << service_id << " instance_id=" << instance_id << " on one matched domain";
            continue;
        }
        any_succeeded = true;
    }

    if (!any_succeeded)
    {
        return score::MakeUnexpected(dds::DdsGwError::Error);
    }
    return {};
}

} // namespace dds_gateway::ddsd::admin
