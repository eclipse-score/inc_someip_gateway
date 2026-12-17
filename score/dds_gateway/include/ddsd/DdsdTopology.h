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

#ifndef DDS_GATEWAY_DDSD_DDSDTOPOLOGY_H
#define DDS_GATEWAY_DDSD_DDSDTOPOLOGY_H

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>

#include "score/dds_gateway/include/ddsd/dds/IDdsStack.h"
#include "score/dds_gateway/include/ddsd/dds/IDdsParticipant.h"
#include "score/dds_gateway/include/ddsd/dds/IDdsPublisher.h"
#include "score/dds_gateway/include/ddsd/dds/IDdsSubscriber.h"
#include "score/dds_gateway/include/ddsd/dds/IDdsTopic.h"
#include "score/dds_gateway/include/configparser/ConfigParser.h"
#include "score/dds_gateway/include/types/TypeRegistry.h"

namespace dds_gateway::ddsd {

struct DomainContext {
    uint32_t domain_id{};
    std::unique_ptr<dds::IDdsParticipant> participant;
    std::unique_ptr<dds::IDdsPublisher> publisher;
    std::unique_ptr<dds::IDdsSubscriber> subscriber;
};

using DomainMap = std::unordered_map<uint32_t, DomainContext>;
using TopicMap = std::unordered_map<std::string, std::shared_ptr<dds::IDdsTopic>>;

/**
 * @brief Builds the DDS domains and their corresponding participants, publishers, and subscribers.
 *
 * @param config The parsed configuration containing unique domain IDs.
 * @param dds_stack Reference to the DDS stack instance.
 * @return A result containing the built DomainMap, or an error.
 */
score::Result<DomainMap> BuildDomains(const config::ParsedConfig& config, dds::IDdsStack& dds_stack);

/**
 * @brief Builds the DDS topics for each unique (domain_id, topic_name) pair.
 *
 * @param config The parsed configuration containing topic definitions.
 * @param domains The previously built map of domains.
 * @param type_registry Registry containing the data types to associate with the topics.
 * @return A result containing the built TopicMap, or an error.
 */
score::Result<TopicMap> BuildTopics(const config::ParsedConfig& config, DomainMap& domains,
                                    const dds_gateway::dds::TypeRegistry& type_registry);

/**
 * @brief Generates a shared "<domain_id>/<topic_name>" key to uniquely identify and deduplicate topics.
 *
 * @param domain_id The DDS domain ID.
 * @param topic_name The name of the DDS topic.
 * @return The generated topic key string.
 */
std::string TopicKey(uint32_t domain_id, std::string_view topic_name);

} // namespace dds_gateway::ddsd

#endif  // DDS_GATEWAY_DDSD_DDSDTOPOLOGY_H
