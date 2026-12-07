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

#ifndef DDS_GATEWAY_DDSD_ADMIN_ADMINTOPICBUILDER_H
#define DDS_GATEWAY_DDSD_ADMIN_ADMINTOPICBUILDER_H

#include <cstdint>
#include <map>
#include <memory>
#include <string>

#include "score/dds_gateway/include/configparser/Config.h"
#include "score/dds_gateway/include/ddsd/DdsdTopology.h"
#include "score/dds_gateway/include/ddsd/dds/IDdsTopic.h"
#include "score/dds_gateway/include/error/DdsGwError.h"

namespace dds_gateway::ddsd::admin
{

/// @brief Deployment-provided parameters for one domain's Admin Topic.
/// topic_name and domain_id are always set explicitly by CreateAll() from
/// dds::config::ParsedConfig -- the defaults below only apply if Create()
/// is called directly (e.g. from a test) without going through CreateAll().
struct AdminTopicConfig
{
    /// SD-001: must be identical, for a given domain, across every ddsd in
    /// the discovery scope. Sourced from
    /// config.explicit_service_discovery.admin_topics[domain_id].
    std::string topic_name;

    /// SD-001/SD-046: which already-built domain (from DomainMap /
    /// config.unique_domain_ids) hosts this Admin Topic. Must exist in the
    /// DomainMap passed to Create().
    uint32_t domain_id{0};

    /// SD-056: bounds how long ungraceful provider loss (crash/power-loss,
    /// no time to write UNAVAILABLE) takes to be detected on the remote
    /// side. Deliberately finite (unlike TopicConfig's own generic default
    /// of "infinite lease", chosen to preserve pre-ESD behaviour for
    /// non-Admin topics). Not (yet) exposed in gateway_config.json --
    /// tune here if your deployment needs a different value.
    uint64_t liveliness_lease_duration_ms{5000};

    /// SD-010: Admin Writer max_instances -- size to the maximum number of
    /// service instances THIS ddsd's local gatewayd(s) may ever advertise
    /// on this domain.
    int32_t max_local_service_instances{256};

    /// SD-011: Admin Reader max_instances -- size to the maximum aggregate
    /// number of remote service instances this ddsd may ever observe on
    /// this domain.
    int32_t max_remote_service_instances{1024};

    /// Whether to create an Admin DataWriter on this domain.
    bool create_writer{true};

    /// Whether to create an Admin DataReader on this domain.
    bool create_reader{true};
};

/// @brief The three entities created by this step, kept alive for the
/// lifetime of ddsd (same ownership pattern as DdsPublishService /
/// DdsSubscribeService instances held in main.cpp).
struct AdminTopicContext
{
    std::shared_ptr<dds::IDdsTopic> topic;
    std::unique_ptr<dds::IDdsDataWriter> writer;
    std::unique_ptr<dds::IDdsDataReader> reader;
};

/// @brief One AdminTopicContext per DDS domain, keyed by domain_id.
using AdminTopicContextMap = std::map<uint32_t, AdminTopicContext>;

/// @brief Creates the Admin Topic (dynamic type, keyed by ProviderId +
/// ServiceId + InstanceId per SD-003), one Admin DataWriter, and one Admin
/// DataReader for a SINGLE domain, under `domains.at(admin_config.domain_id)`,
/// with QoS per SD-005..SD-012 (Reliable, TransientLocal, KeepLast(1),
/// Automatic liveliness with a finite lease, sized resource limits).
///
/// Prefer CreateAll() below for normal startup use -- this single-domain
/// overload exists for direct/test use and as CreateAll()'s building block.
/// @param domains Map of currently built domains.
/// @param admin_config The configuration parameters for the Admin Topic.
/// @return The built AdminTopicContext on success, or an error.
score::Result<AdminTopicContext> Create(DomainMap& domains, const AdminTopicConfig& admin_config);

/// @brief Creates one Admin Topic per domain in config.unique_domain_ids,
/// per config.explicit_service_discovery.
///
/// - If config.explicit_service_discovery.enabled is false: creates
///   nothing, returns an empty map. (There is nothing to skip per-domain --
///   ESD is an all-or-nothing deployment choice.)
/// - If enabled: for every domain_id in config.unique_domain_ids, looks up
///   that domain's admin_topic name in
///   config.explicit_service_discovery.admin_topics and calls Create().
///   ConfigParser::parse() already validates at config-load time that every
///   such domain has a non-empty admin_topic entry when enabled == true, so
///   a missing entry here is treated as a hard (unexpected) error rather
///   than silently skipped.
///
/// Must be called during ddsd startup, after BuildDomains() and BEFORE
/// BuildTopics() (route-specific/application topics) -- so the Admin
/// Topic(s) exist before any route can attempt to announce itself on them
/// once the data-path step (point 3) is added. Also before ddsd enters its
/// operational wait loop (SD-013).
/// @param domains Map of built domains.
/// @param config The parsed configuration to inspect for Explicit Service Discovery settings.
/// @return A map of AdminTopicContext per domain, or an error.
score::Result<AdminTopicContextMap> CreateAll(DomainMap& domains, const config::ParsedConfig& config);

} // namespace dds_gateway::ddsd::admin

#endif  // DDS_GATEWAY_DDSD_ADMIN_ADMINTOPICBUILDER_H
