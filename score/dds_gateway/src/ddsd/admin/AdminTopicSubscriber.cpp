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
#include "score/dds_gateway/include/ddsd/admin/AdminTopicSubscriber.h"

#include "score/dds_gateway/include/ddsd/admin/AdminTopicCodec.h"
#include "score/dds_gateway/include/error/DdsGwError.h"
#include "score/mw/log/logging.h"

namespace dds_gateway::ddsd::admin
{

namespace
{

/**
 * @brief Applies an availability update to the registry and forwards it to gatewayd via SOCom.
 *
 * Shared logic for normal data sample events and synthetic liveliness loss events.
 * @param context The subscriber context tracking state and references.
 * @param key The admin topic key identifying the service.
 * @param state The newly detected state (Available/Unavailable).
 * @param epoch The epoch generation of the sample.
 */
void ApplyAndForward(AdminSubscriberContext& context, const AdminTopicKey& key, AvailabilityState state,
                     std::optional<uint32_t> epoch)
{
    bool applied = false;
    if (epoch.has_value())
    {
        applied = context.registry->Update(key, state, epoch.value());
    }
    else
    {
        applied = context.registry->SweepToUnavailable(key);
    }

    if (!applied)
    {
        return; // stale/reordered or unchanged -- nothing new to tell gatewayd
    }

    if (context.service_indices == nullptr || context.availability_sender == nullptr)
    {
        return;
    }

    service::ServiceKey service_key{key.service_id, key.instance_id};
    const auto it = context.service_indices->find(service_key);
    if (it == context.service_indices->end())
    {
        return; // Unknown service.
    }
    if (it->second.expected_provider_id != key.provider_id)
    {
        score::mw::log::LogWarn() << "[ddsd][admin] Unexpected provider_id=" << key.provider_id
                                  << " for service_id=" << key.service_id
                                  << " (expected " << it->second.expected_provider_id << ")";
        return; // Unexpected provider.
    }

    const bool available = (state == AvailabilityState::kAvailable);
    // TODO(ddsd): pass the ServiceIndex from ISocomControl::ResolveService(own_provider_id, key.service_id,
    // key.instance_id, TransportDirection::kDdsToMwcom), resolved once per key, once ddsd prepares the transport.
    auto socom_result =
        context.availability_sender->SendAvailability(it->second.socom_service_index, available);
    if (!socom_result.has_value())
    {
        score::mw::log::LogError() << "[ddsd][admin] SendAvailability failed for service_id=" << key.service_id
                                   << " instance_id=" << key.instance_id
                                   << " (service_index=" << it->second.socom_service_index
                                   << "): " << socom_result.error().Message();
    }
    else
    {
        score::mw::log::LogInfo() << "[ddsd][admin] Forwarded to gatewayd via SOCom: service_id=" << key.service_id
                                  << " instance_id=" << key.instance_id << " -> "
                                  << (available ? "AVAILABLE" : "UNAVAILABLE");
    }
}

} // namespace

/**
 * @brief DDS callback triggered when a new admin topic sample is received.
 *
 * @param user_ctx Opaque pointer to AdminSubscriberContext.
 * @param samples Array of serialized samples.
 * @param count Number of samples.
 * @return DDS status indicating result.
 */
dds::DdsStatus OnAdminSampleAvailable(void* user_ctx, const dds::SerializedSampleView* samples, std::size_t count)
{
    auto* context = static_cast<AdminSubscriberContext*>(user_ctx);

    for (std::size_t i = 0; i < count; ++i)
    {
        const auto& view = samples[i];

        auto sample_result = DecodeAdminTopicSample(view.data, view.size);
        if (!sample_result.has_value())
        {
            score::mw::log::LogError() << "[ddsd][admin] Failed to decode Admin Topic sample on domain "
                                        << context->domain_id << " (" << view.size << " bytes), dropping";
            continue;
        }
        const AdminTopicSample& sample = sample_result.value();

        // Remember this key regardless of state -- needed so a later
        // liveliness-loss sweep on this domain knows what to mark
        // Unavailable even if the LAST thing received for this key was
        // already Unavailable (still correct to include: harmless no-op
        // via the stale/reordered epoch check in ApplyAndForward).
        context->known_keys.insert(sample.key);

        ApplyAndForward(*context, sample.key, sample.state, sample.epoch);
    }

    return dds::DdsStatus::Ok;
}

/**
 * @brief DDS callback triggered when a remote admin writer loses liveliness.
 *
 * @param user_ctx Opaque pointer to AdminSubscriberContext.
 * @param alive_writer_count The new count of live writers on the topic.
 * @param alive_writer_count_change The difference compared to the previous count.
 */
void OnAdminLivelinessChanged(void* user_ctx, int32_t alive_writer_count, int32_t alive_writer_count_change)
{
    auto* context = static_cast<AdminSubscriberContext*>(user_ctx);

    score::mw::log::LogInfo() << "[ddsd][admin] Liveliness changed on domain " << context->domain_id
                               << ": alive_writer_count=" << alive_writer_count
                               << " (change=" << alive_writer_count_change << ")";

    if (alive_writer_count_change >= 0)
    {
        // A writer (re)joined or nothing meaningful changed -- not a loss.
        // Recovery (a peer coming back with fresh AVAILABLE announcements)
        // is handled naturally by OnAdminSampleAvailable when its next real
        // sample arrives; no action needed here on the increase path.
        return;
    }

    // KNOWN LIMITATION (see AdminTopicSubscriber.h): this cannot currently
    // distinguish WHICH remote writer went not-alive if more than one was
    // publishing on this domain -- it sweeps every key ever seen on this
    // domain's reader. Correct for the common one-remote-peer-per-domain
    // topology; see the header for how to extend to per-writer precision.
    if (context->known_keys.empty())
    {
        score::mw::log::LogInfo() << "[ddsd][admin] Liveliness lost on domain " << context->domain_id
                                   << " but no keys were ever seen there -- nothing to sweep.";
        return;
    }

    score::mw::log::LogInfo() << "[ddsd][admin] Remote Admin Writer lost on domain " << context->domain_id
                               << " -- sweeping " << context->known_keys.size()
                               << " known key(s) to UNAVAILABLE (retaining epoch)";

    for (const auto& key : context->known_keys)
    {
        ApplyAndForward(*context, key, AvailabilityState::kUnavailable, std::nullopt);
    }
}

/**
 * @brief Creates an AdminTopicSubscriber and registers DDS callbacks.
 *
 * @param admin_topic_contexts Map of built admin topic contexts.
 * @param domain_ids Domains to subscribe on.
 * @param registry Reference to the service availability registry.
 * @param transport_sender The transport sender linking to gatewayd.
 * @param own_provider_id The local daemon's provider ID.
 * @return Unique pointer to the created subscriber, or error.
 */
score::Result<std::unique_ptr<AdminTopicSubscriber>> AdminTopicSubscriber::subscribe_admin_topic(
    const config::ParsedConfig& config,
    AdminTopicContextMap& admin_topic_contexts,
    const std::set<uint32_t>& domain_ids,
    ServiceAvailabilityRegistry& registry,
    network::ISocomControl& socom_control,
    dds_gateway::network::IAvailabilitySender& availability_sender)
{
    auto subscriber = std::unique_ptr<AdminTopicSubscriber>(new AdminTopicSubscriber());

    for (const auto& group : config.remote_services)
    {
        if (!group.expected_provider_id.has_value())
        {
            score::mw::log::LogError() << "[ddsd][admin] Missing expected_provider_id for remote service: "
                                       << group.key.service_id << ":" << group.key.instance_id;
            return score::MakeUnexpected(dds::DdsGwError::BadParameter);
        }
        auto result = socom_control.ResolveService(
            config.local_provider_id,
            group.key.service_id,
            group.key.instance_id,
            network::TransportDirection::kDdsToMwcom);
        if (!result.has_value())
        {
            score::mw::log::LogError() << "[ddsd][admin] Failed to resolve service index for "
                                       << group.key.service_id << ":" << group.key.instance_id << ": "
                                       << result.error().Message();
            return score::Unexpected{result.error()};
        }
        const auto inserted = subscriber->availability_indices_.emplace(
            group.key,
            AvailabilityRoute{
                *group.expected_provider_id,
                result.value()
            });
        if (!inserted.second)
        {
            score::mw::log::LogError() << "[ddsd][admin] Duplicate service in remote_services: "
                                       << group.key.service_id << ":" << group.key.instance_id;
            return score::MakeUnexpected(dds::DdsGwError::BadParameter);
        }
    }

    score::mw::log::LogInfo() << "[ddsd][admin] subscribe_admin_topic: attempting to subscribe on "
                               << domain_ids.size() << " domain(s) (of " << admin_topic_contexts.size()
                               << " total Admin Topic(s) built)";

    for (uint32_t domain_id : domain_ids)
    {
        auto ctx_it = admin_topic_contexts.find(domain_id);
        if (ctx_it == admin_topic_contexts.end())
        {
            score::mw::log::LogError() << "[ddsd][admin] subscribe_admin_topic: no AdminTopicContext for domain_id "
                                        << domain_id << ", skipping (was this domain in unique_domain_ids?)";
            continue;
        }
        AdminTopicContext& admin_topic = ctx_it->second;

        if (!admin_topic.reader)
        {
            score::mw::log::LogError() << "[ddsd][admin] subscribe_admin_topic: no reader for domain " << domain_id
                                        << ", skipping";
            continue;
        }

        auto context = std::make_unique<AdminSubscriberContext>(
            AdminSubscriberContext{&registry, domain_id, &subscriber->availability_indices_, &availability_sender, {}});

        // ORDER MATTERS: set_data_available_callback creates a fresh
        // listener; set_liveliness_changed_callback merges into whatever
        // listener already exists. Calling them in the other order would
        // silently drop data_available.
        auto cb_result = admin_topic.reader->set_data_available_callback(&OnAdminSampleAvailable, context.get());
        if (!cb_result.has_value())
        {
            score::mw::log::LogError()
                << "[ddsd][admin] set_data_available_callback failed for Admin Topic on domain " << domain_id;
            return score::MakeUnexpected(dds::DdsGwError::BadParameter);
        }

        auto liveliness_result =
            admin_topic.reader->set_liveliness_changed_callback(&OnAdminLivelinessChanged, context.get());
        if (!liveliness_result.has_value())
        {
            score::mw::log::LogError()
                << "[ddsd][admin] set_liveliness_changed_callback failed for Admin Topic on domain " << domain_id;
            return score::MakeUnexpected(dds::DdsGwError::BadParameter);
        }

        subscriber->contexts_.push_back(std::move(context));

        score::mw::log::LogInfo() << "[ddsd][admin] Subscribed to Admin Topic on domain " << domain_id
                                   << " (data + liveliness)";
    }

    return subscriber;
}

} // namespace dds_gateway::ddsd::admin
