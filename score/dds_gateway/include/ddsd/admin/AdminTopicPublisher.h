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

#ifndef DDS_GATEWAY_DDSD_ADMIN_ADMINTOPICPUBLISHER_H
#define DDS_GATEWAY_DDSD_ADMIN_ADMINTOPICPUBLISHER_H

#include <cstdint>
#include <map>
#include <mutex>
#include <vector>

#include "score/dds_gateway/include/configparser/Config.h"
#include "score/dds_gateway/include/ddsd/DdsdTopology.h"
#include "score/dds_gateway/include/ddsd/admin/AdminTopicBuilder.h"
#include "score/dds_gateway/include/ddsd/admin/AdminTopicTypes.h"
#include "score/result/result.h"

namespace dds_gateway::ddsd::admin
{

class AdminTopicPublisher
{
  public:
    /// @brief Builds the (provider_id, service_id, instance_id) -> domain_id
    /// index from config.mwcom_to_dds_routes. `domains` and
    /// `admin_topic_contexts` are kept as references (owned by main(),
    /// must outlive this object).
    /// @param config Parsed configuration containing routes.
    /// @param domains Map of built domains.
    /// @param admin_topic_contexts Map of admin topic contexts per domain.
    AdminTopicPublisher(const config::ParsedConfig& config, DomainMap& domains,
                        AdminTopicContextMap& admin_topic_contexts);

    AdminTopicPublisher(const AdminTopicPublisher&) = delete;
    AdminTopicPublisher& operator=(const AdminTopicPublisher&) = delete;
    AdminTopicPublisher(AdminTopicPublisher&&) = delete;
    AdminTopicPublisher& operator=(AdminTopicPublisher&&) = delete;

    /// @brief Finds every Admin Topic (one per domain this route's
    /// destination fans out to) that a (service_id, instance_id,
    /// provider_id) announcement should be published to.
    /// @param service_id The service ID of the announcement.
    /// @param instance_id The instance ID of the announcement.
    /// @param provider_id The provider ID of the announcement.
    /// @return Empty vector (not an error) if no mwcomToDdsRoutes entry
    ///         matches this key, or if a matching domain has no
    ///         AdminTopicContext -- callers should log and skip.
    std::vector<AdminTopicContext*> find_admin_topic(uint16_t service_id, uint16_t instance_id,
                                                       uint16_t provider_id) const;

    /// @brief Serializes an AdminTopicSample {provider_id, service_id,
    /// instance_id, guid, state, epoch} into a CDR byte buffer ready for
    /// publish_payload_to_topic(). `guid` is looked up via the
    /// IDdsParticipant on this route's first matched domain -- if the
    /// route fans out to multiple domains with different participants,
    /// the guid reflects only that first one (SD-055's guid field is
    /// diagnostic-only, not part of the DDS key, so this is a documented
    /// simplification rather than a correctness issue).
    /// @param state The availability state to serialize.
    /// @param service_id The service ID to serialize.
    /// @param instance_id The instance ID to serialize.
    /// @param provider_id The provider ID to serialize.
    /// @return The serialized payload as a byte vector.
    score::Result<std::vector<std::uint8_t>> prepare_payload(AvailabilityState state, uint16_t service_id,
                                                               uint16_t instance_id, uint16_t provider_id);

    /// @brief Writes `payload` to `admin_topic.writer` via write_cdr().
    /// @param admin_topic The admin topic context holding the writer.
    /// @param payload The raw CDR payload to write.
    /// @return Ok on success, error otherwise.
    score::Result<void> publish_payload_to_topic(AdminTopicContext& admin_topic,
                                                  const std::vector<std::uint8_t>& payload);

    /// @brief Convenience wrapper bundling find_admin_topic() +
    /// prepare_payload() + publish_payload_to_topic() (to every matched
    /// domain) into one call -- this is exactly the sequence the mw_to_dds
    /// SOCom trigger (SocomTransport::AvailabilityHandler) needs every time
    /// it fires.
    /// @param service_id The service ID to publish.
    /// @param instance_id The instance ID to publish.
    /// @param provider_id The provider ID to publish.
    /// @param state The state (Available/Unavailable) to publish.
    /// @return Ok if at least one domain was found and published to
    ///         successfully; an error if find_admin_topic() matched
    ///         nothing, or if every publish attempt failed. Individual
    ///         per-domain publish failures are logged but do not abort the
    ///         loop -- a route fanning out to multiple domains should still
    ///         reach the domains that DO work.
    score::Result<void> PublishAvailability(uint16_t service_id, uint16_t instance_id, uint16_t provider_id,
                                             AvailabilityState state);

  private:
    uint32_t NextEpochFor(const AdminTopicKey& key);

    std::map<AdminTopicKey, std::vector<uint32_t>> route_domain_index_;
    DomainMap& domains_;
    AdminTopicContextMap& admin_topic_contexts_;

    std::mutex epoch_mutex_;
    std::map<AdminTopicKey, uint32_t> epoch_sequence_by_key_;
    uint32_t epoch_base_;
};

} // namespace dds_gateway::ddsd::admin

#endif  // DDS_GATEWAY_DDSD_ADMIN_ADMINTOPICPUBLISHER_H
