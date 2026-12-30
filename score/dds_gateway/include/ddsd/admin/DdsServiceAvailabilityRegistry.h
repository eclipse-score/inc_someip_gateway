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

#ifndef DDS_GATEWAY_DDSD_ADMIN_DDSSERVICEAVAILABILITYREGISTRY_H
#define DDS_GATEWAY_DDSD_ADMIN_DDSSERVICEAVAILABILITYREGISTRY_H

#include <cstdint>
#include <map>
#include <mutex>
#include <optional>

#include "score/dds_gateway/include/configparser/Config.h"
#include "score/dds_gateway/include/ddsd/admin/AdminTopicTypes.h"

namespace dds_gateway::ddsd::admin
{

class ServiceAvailabilityRegistry
{
  public:
    ServiceAvailabilityRegistry() = default;

    ServiceAvailabilityRegistry(const ServiceAvailabilityRegistry&) = delete;
    ServiceAvailabilityRegistry& operator=(const ServiceAvailabilityRegistry&) = delete;
    ServiceAvailabilityRegistry(ServiceAvailabilityRegistry&&) = delete;
    ServiceAvailabilityRegistry& operator=(ServiceAvailabilityRegistry&&) = delete;

    /// @brief Pre-seeds one Unavailable entry per unique
    /// (provider_id, service_id, instance_id) found in
    /// config.dds_to_mwcom_routes. Safe to call once at startup, before any
    /// AdminTopicSubscriber is wired up.
    /// @param config The parsed configuration.
    void Initialize(const config::ParsedConfig& config);

    /// @brief Inserts or updates the entry for `key`. Rejects updates with
    /// an older `epoch` than what's already stored (SD-038/SD-039: a
    /// stale/reordered sample must not overwrite a newer state). Upserts
    /// even for keys NOT pre-seeded by Initialize(), so an
    /// unexpected/late-configured provider is still tracked.
    /// @param key The admin topic key identifying the service instance.
    /// @param state The availability state to update to.
    /// @param epoch The generation counter for freshness checks.
    /// @return True if the update was applied, false if rejected as stale.
    [[nodiscard]] bool Update(const AdminTopicKey& key, AvailabilityState state, uint32_t epoch);

    /// @return The current state for `key`, or std::nullopt if `key` has
    /// never been seen (neither pre-seeded nor updated).
    /// @param key The admin topic key to look up.
    std::optional<AvailabilityState> Get(const AdminTopicKey& key) const;

    /// @brief Transitions a key's availability to kUnavailable without advancing
    /// its epoch to a synthetic timestamp. This is used on liveliness loss
    /// so that reconnects with the same epoch (via TransientLocal redelivery)
    /// are not rejected as stale.
    /// @param key The admin topic key to sweep.
    /// @return True if the state was transitioned to kUnavailable, false otherwise.
    [[nodiscard]] bool SweepToUnavailable(const AdminTopicKey& key);

    /**
     * @brief Returns the total number of entries tracked in the registry.
     * @return Number of entries.
     */
    std::size_t Size() const;

  private:
    struct Entry
    {
        AvailabilityState state{AvailabilityState::kUnavailable};
        uint32_t epoch{0};
    };

    mutable std::mutex mutex_;
    std::map<AdminTopicKey, Entry> entries_;
};

} // namespace dds_gateway::ddsd::admin

#endif  // DDS_GATEWAY_DDSD_ADMIN_DDSSERVICEAVAILABILITYREGISTRY_H
