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
#include "score/dds_gateway/include/ddsd/DdsdRuntime.h"
#include "score/dds_gateway/include/error/DdsGwError.h"
#include "score/dds_gateway/include/ddsd/admin/AdminTopicBuilder.h"
#include "score/dds_gateway/include/types/TypeRegistryBuilder.h"
#include "score/mw/log/logging.h"

#include <set>
#include <exception>

namespace dds_gateway::ddsd
{

    namespace
    {

        /**
         * @brief Collects a unique set of DDS domain IDs from all DDS-to-Middleware routes.
         * @param config The parsed configuration containing the routing rules.
         * @return A std::set containing the unique domain IDs found in the dds_to_mwcom_routes.
         */
        std::set<uint32_t> CollectDdsToMwDomainIds(const config::ParsedConfig &config)
        {
            std::set<uint32_t> domain_ids;
            for (const auto &route : config.dds_to_mwcom_routes)
            {
                if (route.dds_source.has_value())
                {
                    for (uint32_t id : route.dds_source->domain_ids)
                    {
                        domain_ids.insert(id);
                    }
                }
            }
            return domain_ids;
        }

    } // namespace

    DdsdRuntime::~DdsdRuntime() noexcept
    {
        // This is a safety boundary: returning from destruction while
        // WaitSet/SOCom callbacks can access owned contexts causes UAF.
        // There is no safe C++ recovery once destruction has begun.
        if (!StopAndDrain().has_value())
        {
            std::terminate(); 
        } 
    }

    score::Result<std::unique_ptr<DdsdRuntime>> DdsdRuntime::Create(
        const config::ParsedConfig &config, std::unique_ptr<dds::IDdsStack> stack,
        runtime::RuntimeCapacity capacity)
    {

        auto runtime = std::unique_ptr<DdsdRuntime>(new DdsdRuntime(capacity));
        runtime->stack_ = std::move(stack);

        auto type_registry_result = dds_gateway::dds::BuildTypeRegistry(config, runtime->capacity_);
        if (!type_registry_result.has_value())
        {
            return score::Unexpected{type_registry_result.error()};
        }
        runtime->type_registry_ = std::move(type_registry_result).value();

        auto domains_result = BuildDomains(config, *runtime->stack_);
        if (!domains_result.has_value())
        {
            return score::Unexpected{domains_result.error()};
        }
        runtime->domains_ = std::move(domains_result).value();

        auto topics_result = BuildTopics(config, runtime->domains_, runtime->type_registry_);
        if (!topics_result.has_value())
        {
            return score::Unexpected{topics_result.error()};
        }
        runtime->topics_ = std::move(topics_result).value();

        if (config.explicit_service_discovery.has_value() && config.explicit_service_discovery->enabled)
        {
            auto admin_topics_result = admin::CreateAll(runtime->domains_, config);
            if (!admin_topics_result.has_value())
            {
                return score::Unexpected{admin_topics_result.error()};
            }
            runtime->admin_topics_ = std::move(admin_topics_result).value();
        }

        auto transport_result = network::SocomTransport::Create(
            network::TransportRole::kDdsd, config.transport);
        if (!transport_result.has_value())
        {
            return score::Unexpected{transport_result.error()};
        }
        runtime->transport_ = std::move(transport_result).value();

        auto prepare_result = runtime->transport_->PrepareStorage(config, runtime->type_registry_, runtime->capacity_);
        if (!prepare_result.has_value())
        {
            return score::Unexpected{prepare_result.error()};
        }

        const bool has_mw_to_dds_routes = !config.mwcom_to_dds_routes.empty();
        const bool has_dds_to_mw_routes = !config.dds_to_mwcom_routes.empty();

        runtime->admin_publisher_ = std::make_unique<admin::AdminTopicPublisher>(
            config, runtime->domains_, runtime->admin_topics_);
            
        if (has_mw_to_dds_routes)
        {
            runtime->transport_->SetAvailabilityHandler(
                [admin_publisher = runtime->admin_publisher_.get()](
                    service::ProviderId provider_id, service::ServiceKey service,
                    bool available)
                {
                    const auto state = available
                                           ? admin::AvailabilityState::kAvailable
                                           : admin::AvailabilityState::kUnavailable;
                    (void)admin_publisher->PublishAvailability(
                        service.service_id, service.instance_id, provider_id, state);
                });
        }
        else
        {
            runtime->transport_->SetAvailabilityHandler(
                [](service::ProviderId, service::ServiceKey, bool) {});
        }

        auto publisher_result = DdsPublishService::Create(
            config, runtime->domains_, runtime->topics_, runtime->capacity_);
        if (!publisher_result.has_value())
        {
            return score::Unexpected{publisher_result.error()};
        }
        runtime->publisher_ = std::move(publisher_result).value();

        runtime->transport_->SetDataHandler(
            [publisher = runtime->publisher_.get()](
                service::ProviderId provider, service::ServiceKey service_key,
                service::EventId event_id, service::ByteView payload)
            {
                publisher->OnGatewayMessage(provider, service_key, event_id, payload);
            });

        auto subscriber_result = DdsSubscribeService::Create(
            config, runtime->domains_, runtime->topics_, *runtime->transport_,
            *runtime->transport_, runtime->capacity_);
        if (!subscriber_result.has_value())
        {
            return score::Unexpected{subscriber_result.error()};
        }
        runtime->subscriber_ = std::move(subscriber_result).value();

        if (has_dds_to_mw_routes)
        {
            runtime->availability_registry_.Initialize(config);

            const std::set<uint32_t> dds_to_mw_domain_ids = CollectDdsToMwDomainIds(config);
            if (!runtime->admin_topics_.empty() && !dds_to_mw_domain_ids.empty())
            {
                auto admin_subscriber_result = admin::AdminTopicSubscriber::subscribe_admin_topic(
                    config, runtime->admin_topics_, dds_to_mw_domain_ids, runtime->availability_registry_,
                    *runtime->transport_, *runtime->transport_);
                if (!admin_subscriber_result.has_value())
                {
                    return score::Unexpected{admin_subscriber_result.error()};
                }
                runtime->admin_subscriber_ = std::move(admin_subscriber_result).value();
            }
        }

        return runtime;
    }

    score::Result<void> DdsdRuntime::Start()
    {
        {
            std::lock_guard<std::mutex> guard(lifecycle_mutex_);
            if (lifecycle_ == Lifecycle::kRunning) return {};
            if (lifecycle_ != Lifecycle::kPrepared) {
                return score::MakeUnexpected(::dds::DdsGwError::PreconditionNotMet);
            }
            lifecycle_ = Lifecycle::kStarting;
        }
        if (!transport_) {
            std::lock_guard<std::mutex> guard(lifecycle_mutex_);
            lifecycle_ = Lifecycle::kFailed;
            lifecycle_cv_.notify_all();
             return score::MakeUnexpected(::dds::DdsGwError::NotInitialized);
         }
        auto result = transport_->Start();
        if (result.has_value()) {
            auto started = stack_->StartDispatch();
            if (!started.has_value()) {
                // Some domains may already have active workers. We must join
                // all of them before any SOCom buffer or callback target is
                // released. If joining fails, fail-stop rather than risk UAF.
                if (!stack_->StopDispatchAndDrain().has_value()) std::terminate();
                transport_->StopIngressAndDrain();
                result = score::Unexpected{started.error()};
            }
        }
        {
            std::lock_guard<std::mutex> guard(lifecycle_mutex_);
            lifecycle_ = result.has_value() ? Lifecycle::kRunning : Lifecycle::kFailed;
        }
        lifecycle_cv_.notify_all();
        return result;
    }

    score::Result<void> DdsdRuntime::StopAndDrain()
    {
        {
            std::unique_lock<std::mutex> guard{
                lifecycle_mutex_};

            lifecycle_cv_.wait(
                guard,
                [this]()
                {
                    return
                        lifecycle_ != Lifecycle::kStarting &&
                        lifecycle_ != Lifecycle::kStopping;
                });

            if (lifecycle_ == Lifecycle::kStopped)
            {
                return {};
            }

            lifecycle_ = Lifecycle::kStopping;
        }

        // Common completion handling.
        //
        // A failed drain leaves the runtime in kFailed.
        // Dependent resources remain alive.
        const auto finish =
            [this](score::Result<void> result)
                -> score::Result<void>
        {
            {
                const std::lock_guard<std::mutex> guard{
                    lifecycle_mutex_};

                shutdown_succeeded_ = result.has_value();

                lifecycle_ =
                    shutdown_succeeded_
                        ? Lifecycle::kStopped
                        : Lifecycle::kFailed;
            }

            lifecycle_cv_.notify_all();

            return result;
        };

        // Phase 1:
        // Stop DDS dispatch workers before releasing
        // any reader contexts or SOCom sample sinks.
        if (stack_)
        {
            auto result =
                stack_->StopDispatchAndDrain();

            if (!result.has_value())
            {
                return finish(std::move(result));
            }
        }

        // Phase 2:
        // Prevent new SOCom application callbacks and
        // wait for previously admitted callbacks.
        if (transport_)
        {
            transport_->StopIngressAndDrain();
        }

        // Phase 3:
        // Drain all Admin Topic reader callbacks.
        for (auto& [domain_id, admin_ctx] : admin_topics_)
        {
            if (!admin_ctx.reader)
            {
                continue;
            }

            auto result =
                admin_ctx.reader->StopCallbacksAndDrain();

            if (!result.has_value())
            {
                score::mw::log::LogError()
                    << "[ddsd] Admin Topic drain failed"
                    << ", domain=" << domain_id
                    << ": " << result.error().Message();

                return finish(std::move(result));
            }
        }

        // Phase 4:
        // Stop DDS-to-SOCom application producers.
        if (subscriber_)
        {
            auto result =
                subscriber_->StopAndDrain();

            if (!result.has_value())
            {
                return finish(std::move(result));
            }
        }

        // Phase 5:
        // Stop SOCom-to-DDS publication processing.
        if (publisher_)
        {
            auto result =
                publisher_->StopAndDrain();

            if (!result.has_value())
            {
                return finish(std::move(result));
            }
        }

        // Phase 6:
        // All application producers and callbacks have
        // been drained. The transport additionally waits
        // for outstanding writable sample ownership.
        if (transport_)
        {
            transport_->ReleaseResources();
        }

        return finish(score::Result<void>{});
    }

} // namespace dds_gateway::ddsd
