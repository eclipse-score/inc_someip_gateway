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
#ifndef DDS_GATEWAY_DDSD_ADMIN_ADMINTOPICTYPES_H
#define DDS_GATEWAY_DDSD_ADMIN_ADMINTOPICTYPES_H

#include <cstdint>
#include <string>
#include <tuple>

namespace dds_gateway::ddsd::admin
{

/// @brief Service availability, as published on the Explicit Service
/// Discovery Admin Topic. Wire representation is a single byte (see
/// AdminTopicDataType's "state" member, kind="uint8") so it survives
/// across dynamic-type CDR without any enum-string mapping.
enum class AvailabilityState : uint8_t
{
    kUnavailable = 0,
    kAvailable = 1,
};

/// @brief DDS key fields for the Admin Topic (SD-003, SD-004).
///
/// (ProviderId, ServiceId, InstanceId) together identify one DDS keyed
/// instance. ProviderId must be unique within the discovery scope
/// (SD-004, enforced by configuration validation, not by this struct).
struct AdminTopicKey
{
    uint16_t provider_id{0};
    uint16_t service_id{0};
    uint16_t instance_id{0};
    bool operator==(const AdminTopicKey& other) const noexcept
    {
        return provider_id == other.provider_id && service_id == other.service_id &&
               instance_id == other.instance_id;
    }
 
    /// @brief Enables use as a std::map key (ServiceAvailabilityRegistry,
    /// AdminTopicPublisher's route index).
    bool operator<(const AdminTopicKey& other) const noexcept
    {
        return std::tie(provider_id, service_id, instance_id) <
               std::tie(other.provider_id, other.service_id, other.instance_id);
    }
};

/// @brief Full Admin Topic sample: key fields plus payload fields.
///
/// `guid` is the DDS participant GUID of the publishing ddsd, included in
/// the payload for diagnostics/traceability (SD-055) -- it is NOT part of
/// the DDS key; ProviderId is what disambiguates ownership (SD-003, SD-041).
///
/// `epoch` is a monotonically increasing generation counter, incremented
/// each time the owning ddsd (re)starts. It exists to satisfy SD-038/SD-039:
/// a reader must reject a stale/reordered sample rather than let it
/// overwrite a newer one, and must not let a delayed pre-restart sample
/// override a post-restart state. This field is a design addition on top of
/// the four fields shown in the original schema sketch (GUID, ServiceID,
/// InstanceID, Availability State) -- flagged in the design document's Open
/// Items section; confirm before treating it as final.
///
/// This struct is the LOGICAL sample. Step 1 (this patch) only creates the
/// DDS entities and the wire schema (AdminTopicDataType) -- it does not yet
/// serialize/write or read/deserialize AdminTopicSample instances.
struct AdminTopicSample
{
    AdminTopicKey key;
    std::string guid;
    AvailabilityState state{AvailabilityState::kUnavailable};
    uint32_t epoch{0};
};

} // namespace dds_gateway::ddsd::admin

#endif  // DDS_GATEWAY_DDSD_ADMIN_ADMINTOPICTYPES_H
