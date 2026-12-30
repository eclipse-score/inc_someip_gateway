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

#ifndef DDS_GATEWAY_DDSD_ADMIN_ADMINTOPICSUBSCRIBER_H
#define DDS_GATEWAY_DDSD_ADMIN_ADMINTOPICSUBSCRIBER_H

#include <cstdint>
#include <ctime>
#include <memory>
#include <set>
#include <vector>
#include <map>
#include <utility>

#include "score/dds_gateway/include/configparser/Config.h"
#include "score/dds_gateway/include/ddsd/admin/AdminTopicBuilder.h"
#include "score/dds_gateway/include/ddsd/admin/AdminTopicTypes.h"
#include "score/dds_gateway/include/ddsd/admin/DdsServiceAvailabilityRegistry.h"
#include "score/dds_gateway/include/ddsd/dds/IDdsSubscriber.h"
#include "score/dds_gateway/include/network/GatewayTransport.h"
#include "score/dds_gateway/include/network/IAvailabilitySender.h"
#include "score/dds_gateway/include/network/ISocomControl.h"
#include "score/dds_gateway/include/types/GatewayTypes.h"
#include "score/result/result.h"

namespace dds_gateway::ddsd::admin
{

struct AvailabilityRoute final
{
    service::ProviderId expected_provider_id{};
    network::ServiceIndex socom_service_index{
        network::kInvalidServiceIndex
    };
};

using AvailabilityIndexMap =
    std::map<service::ServiceKey, AvailabilityRoute>;

struct AdminSubscriberContext
{
    ServiceAvailabilityRegistry* registry{nullptr}; // not owned; must outlive the reader
    uint32_t domain_id{0};

    const AvailabilityIndexMap* service_indices{nullptr}; // not owned; outlives context
    dds_gateway::network::IAvailabilitySender* availability_sender{nullptr}; // not owned

    // Every key ever seen AVAILABLE (or UNAVAILABLE) on THIS domain's
    // reader. Swept to Unavailable if this domain's remote Admin Writer
    // loses liveliness.
    std::set<AdminTopicKey> known_keys;
};

/**
 * @brief Free-function trampoline registered as the DataAvailableCallback for the Admin Topic reader.
 *
 * @param user_ctx The context pointer (cast to AdminSubscriberContext).
 * @param samples The serialized samples received.
 * @param count The number of samples.
 * @return DDS status indicating success or failure.
 */
dds::DdsStatus OnAdminSampleAvailable(void* user_ctx, const dds::SerializedSampleView* samples, std::size_t count);

/**
 * @brief Free-function trampoline registered as the LivelinessChangedCallback for the Admin Topic reader.
 *
 * @param user_ctx The context pointer (cast to AdminSubscriberContext).
 * @param alive_writer_count The new count of alive writers.
 * @param alive_writer_count_change The change in alive writer count.
 */
void OnAdminLivelinessChanged(void* user_ctx, int32_t alive_writer_count, int32_t alive_writer_count_change);

class AdminTopicSubscriber
{
  public:
    /// @brief Registers OnAdminSampleAvailable AND OnAdminLivelinessChanged
    /// on the Admin Topic reader for every domain in `domain_ids` -- NOT
    /// every domain in admin_topic_contexts (see the .h's file header
    /// comment history for why: domains used only by mwcomToDdsRoutes must
    /// not be subscribed here).
    ///
    /// `registry`, `transport_sender`, and `admin_topic_contexts` must all
    /// outlive the returned AdminTopicSubscriber.
    /// @param config Parsed configuration detailing remote services and admin topics.
    /// @param admin_topic_contexts Map of available Admin Topic contexts.
    /// @param domain_ids Set of domain IDs to subscribe to.
    /// @param registry The service availability registry to update.
    /// @param socom_control Inbound/control SOCom interface used to resolve service indices.
    /// @param availability_sender The transport used to notify mw_com of changes.
    /// @return The built AdminTopicSubscriber instance, or an error.
    static score::Result<std::unique_ptr<AdminTopicSubscriber>> subscribe_admin_topic(
        const config::ParsedConfig& config,
        AdminTopicContextMap& admin_topic_contexts,
        const std::set<uint32_t>& domain_ids,
        ServiceAvailabilityRegistry& registry,
        network::ISocomControl& socom_control,
        dds_gateway::network::IAvailabilitySender& availability_sender);

    AdminTopicSubscriber(const AdminTopicSubscriber&) = delete;
    AdminTopicSubscriber& operator=(const AdminTopicSubscriber&) = delete;
    AdminTopicSubscriber(AdminTopicSubscriber&&) = delete;
    AdminTopicSubscriber& operator=(AdminTopicSubscriber&&) = delete;

  private:
    AdminTopicSubscriber() = default;

    AvailabilityIndexMap availability_indices_;
    std::vector<std::unique_ptr<AdminSubscriberContext>> contexts_;
};

} // namespace dds_gateway::ddsd::admin

#endif  // DDS_GATEWAY_DDSD_ADMIN_ADMINTOPICSUBSCRIBER_H
