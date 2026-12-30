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
#include "score/dds_gateway/include/ddsd/admin/DdsServiceAvailabilityRegistry.h"

#include "score/mw/log/logging.h"

namespace dds_gateway::ddsd::admin
{

/**
 * @brief Initializes the registry, locking and clearing any current state.
 *
 * @param config Parsed configuration detailing the required services.
 */
void ServiceAvailabilityRegistry::Initialize(const config::ParsedConfig& config)
{
    std::lock_guard<std::mutex> lock(mutex_);
    entries_.clear();

    score::mw::log::LogInfo() << "[ddsd][admin] ServiceAvailabilityRegistry initialized empty ("
                               << config.dds_to_mwcom_routes.size()
                               << " ddsToMwcomRoutes route(s) configured -- entries will appear as real "
                                  "Admin Topic samples arrive).";
}

/**
 * @brief Upserts an availability update to the registry subject to staleness checks.
 *
 * @param key Struct denoting the remote service identity instance.
 * @param state New availability state.
 * @param epoch Chronological sequence matching mechanism indicating timeline freshness.
 * @return True if applied, false if rejected as stale or re-ordered.
 */
bool ServiceAvailabilityRegistry::Update(const AdminTopicKey& key, AvailabilityState state, uint32_t epoch)
{
    std::lock_guard<std::mutex> lock(mutex_);

    auto it = entries_.find(key);
    if (it != entries_.end())
    {
        if (epoch < it->second.epoch)
        {
            score::mw::log::LogDebug() << "[ddsd][admin] Ignoring stale Admin Topic sample for provider_id="
                                       << key.provider_id << " service_id=" << key.service_id
                                       << " instance_id=" << key.instance_id << " (epoch " << epoch
                                       << " < current " << it->second.epoch << ")";
            return false;
        }
        it->second.state = state;
        it->second.epoch = epoch;
    }
    else
    {
        entries_.emplace(key, Entry{state, epoch});
    }

    score::mw::log::LogInfo() << "[ddsd][admin] ServiceAvailabilityRegistry: provider_id=" << key.provider_id
                               << " service_id=" << key.service_id << " instance_id=" << key.instance_id << " -> "
                               << (state == AvailabilityState::kAvailable ? "AVAILABLE" : "UNAVAILABLE")
                               << " (epoch " << epoch << ")";
    return true;
}

/**
 * @brief Attempts to fetch the last known availability state of a given key.
 *
 * @param key Requested service identity key.
 * @return std::optional wrapped AvailabilityState, populated if found.
 */
std::optional<AvailabilityState> ServiceAvailabilityRegistry::Get(const AdminTopicKey& key) const
{
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = entries_.find(key);
    if (it == entries_.end())
    {
        return std::nullopt;
    }
    return it->second.state;
}

bool ServiceAvailabilityRegistry::SweepToUnavailable(const AdminTopicKey& key)
{
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = entries_.find(key);
    if (it == entries_.end())
    {
        return false;
    }

    if (it->second.state == AvailabilityState::kUnavailable)
    {
        return false;
    }

    it->second.state = AvailabilityState::kUnavailable;
    score::mw::log::LogInfo() << "[ddsd][admin] ServiceAvailabilityRegistry: swept provider_id=" << key.provider_id
                               << " service_id=" << key.service_id << " instance_id=" << key.instance_id
                               << " -> UNAVAILABLE (retained epoch " << it->second.epoch << ")";
    return true;
}

/**
 * @brief Thread-safe count check.
 *
 * @return Total number of known tracked keys in this registry.
 */
std::size_t ServiceAvailabilityRegistry::Size() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return entries_.size();
}

} // namespace dds_gateway::ddsd::admin
