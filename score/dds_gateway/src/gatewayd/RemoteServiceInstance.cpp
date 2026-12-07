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
#include "score/dds_gateway/include/gatewayd/RemoteServiceInstance.h"
#include "score/dds_gateway/include/error/DdsGwError.h"
#include "score/mw/log/logging.h"
#include <utility>
#include <vector>

namespace dds_gateway::service
{

using Error = ::dds::DdsGwError;

namespace
{
constexpr std::size_t kCdrEncapsulationHeaderSize{4U};
}

RemoteServiceInstance::RemoteServiceInstance(ServiceKey key, GenericSkeleton &&skeleton,
                                             const dds::DynamicSerializer &serializer)
    : key_(key), skeleton_(std::move(skeleton)), serializer_(serializer)
{
}

RemoteServiceInstance::~RemoteServiceInstance() noexcept
{
    Shutdown();
}

score::Result<std::unique_ptr<RemoteServiceInstance>>
RemoteServiceInstance::Create(const config::ServiceGroup &group, const dds::TypeRegistry &types,
                              const dds::DynamicSerializer &serializer)
{
    namespace mw = score::mw::com::impl;
    auto specifier = mw::InstanceSpecifier::Create(std::string(group.instance_specifier));

    if (!specifier.has_value())
    {
        return score::Unexpected(specifier.error());
    }

    // The middleware requires one EventInfo per named event. Resolve each type once
    // and retain the same pointer and size bounds in the final routing context.
    std::vector<mw::EventInfo> metadata;
    metadata.reserve(group.events.size());
    std::map<EventId, EventContext> contexts;

    for (const auto &configured : group.events)
    {
        const auto *type = types.Find(configured.data_type_id);

        if (!type)
        {
            return score::MakeUnexpected(Error::DynamicTypeNotFound);
        }

        const auto native_size = type->SizeBounds().native_bytes;

        if (!contexts
                 .emplace(configured.event_id,
                          EventContext{type, nullptr, native_size, type->DefaultSerializedSize()})
                 .second)
        {
            return score::MakeUnexpected(Error::DuplicateEventId);
        }
        metadata.push_back(mw::EventInfo{configured.event_name, {native_size, type->Alignment()}});
    }
    mw::GenericSkeletonServiceElementInfo info;
    info.events = score::cpp::span<const mw::EventInfo>{metadata.data(), metadata.size()};
    auto skeleton = GenericSkeleton::Create(specifier.value(), info);

    if (!skeleton.has_value())
    {
        return score::Unexpected(skeleton.error());
    }

    // Move the skeleton into its final owner before caching event addresses.
    auto instance = std::unique_ptr<RemoteServiceInstance>(
        new RemoteServiceInstance(group.key, std::move(skeleton).value(), serializer));

    // GetEvents() returns a non-owning, read-only view
    // of the GenericSkeleton-owned event map.
    //
    // The event objects remain valid throughout the
    // lifetime of the retained GenericSkeleton, including
    // subsequent OfferService()/StopOfferService() cycles.    
    const auto events = instance->skeleton_.GetEvents();

    for (const auto &configured : group.events)
    {
        const auto it = events.find(configured.event_name);

        if (it == events.cend())
        {
            return score::MakeUnexpected(Error::EventNotFound);
        }

        // The underlying event object is mutable, but
        // GetEvents() exposes a read-only view.
        //
        // Mutable access is required by Allocate() and Send().
        // The cached pointer remains valid for the lifetime
        // of the retained GenericSkeleton.
        contexts.find(configured.event_id)->second.event = &const_cast<SkeletonEvent &>(it->second);
    }
    instance->events_.swap(contexts);

    score::mw::log::LogInfo() << "[remote] Created skeleton "
        << group.key.service_id << "/" << group.key.instance_id
        << ", events=" << group.events.size();

    return instance;
}

void RemoteServiceInstance::CloseDelivery() noexcept
{
    std::lock_guard<std::mutex> lock(delivery_mutex_);
    accepting_delivery_ = false;
}

score::Result<void> RemoteServiceInstance::Offer()
{
    std::lock_guard<std::mutex> operation(operation_mutex_);

    {
        std::lock_guard<std::mutex> lock(delivery_mutex_);

        if (shutting_down_)
        {
            return score::MakeUnexpected(Error::PreconditionNotMet);
        }

        if (offered_)
        {
            // A duplicate availability notification must not
            // reopen delivery admission after withdrawal has
            // already been initiated.
            if (!accepting_delivery_)
            {
                return score::MakeUnexpected(
                    Error::PreconditionNotMet);
            }
            return {};
        }
    }

    score::mw::log::LogInfo() << "[remote] OfferService begin "
        << key_.service_id << "/" << key_.instance_id;

    auto result = skeleton_.OfferService();

    if (!result.has_value())
    {
        score::mw::log::LogError() << "[remote] OfferService failed "
            << key_.service_id << "/" << key_.instance_id
            << ": " << result.error().Message();
        // TODO: Verify transactional rollback guarantees of
        // GenericSkeleton::OfferService().
        //
        // StopOfferService() may not clean up failures occurring
        // before the native service-offered state is established.
        
        // Best-effort cleanup of partially offered resources.
        skeleton_.StopOfferService();
        {
            std::lock_guard<std::mutex> lock(delivery_mutex_);

            offered_ = false;
            accepting_delivery_ = false;
        }

        return result;
    }

    {
        std::lock_guard<std::mutex> lock(delivery_mutex_);
        offered_ = true;
        accepting_delivery_ = true;
    }

    score::mw::log::LogInfo() << "[remote] OfferService complete; admission open "
        << key_.service_id << "/" << key_.instance_id;

    return {};
}

bool RemoteServiceInstance::BeginDelivery() noexcept
{
    std::lock_guard<std::mutex> lock(delivery_mutex_);

    if (!accepting_delivery_)
    {
        return false;
    }
    ++in_flight_deliveries_;

    return true;
}

void RemoteServiceInstance::EndDelivery() noexcept
{
    std::lock_guard<std::mutex> lock(delivery_mutex_);

    if (--in_flight_deliveries_ == 0)
    {
        delivery_drained_.notify_all();
    }
}

void RemoteServiceInstance::CloseAndDrainDelivery() noexcept
{
    std::unique_lock<std::mutex> lock(delivery_mutex_);
    accepting_delivery_ = false;

    // TODO: Establish the maximum delivery-drain duration
    // based on the execution-time guarantees of native
    // Allocate(), Deserialize() and Send().
    //
    // Define the safety reaction if an admitted delivery
    // does not complete within the permitted duration.
    //
    // Never withdraw or destroy native resources while
    // admitted callbacks still own native samples.
    // The wait releases the mutex so admitted callbacks can finish.
    delivery_drained_.wait(lock, [this]
    {
        return in_flight_deliveries_ == 0;
    });
}

RemoteServiceInstance::DeliveryAdmission::DeliveryAdmission(RemoteServiceInstance &owner) noexcept
    : owner_(owner), admitted_(owner.BeginDelivery())
{
}

RemoteServiceInstance::DeliveryAdmission::~DeliveryAdmission()
{
    if (admitted_)
    {
        owner_.EndDelivery();
    }
}

void RemoteServiceInstance::StopOffer() noexcept
{
    std::lock_guard<std::mutex> operation(operation_mutex_);
    WithdrawLocked();
}

void RemoteServiceInstance::WithdrawLocked() noexcept
{
    score::mw::log::LogInfo()
        << "[remote] StopOffer drain begin "
        << key_.service_id << "/"
        << key_.instance_id;

    CloseAndDrainDelivery();

    score::mw::log::LogDebug()
        << "[remote] Drain complete "
        << key_.service_id << "/"
        << key_.instance_id;

    if (!IsOffered())
    {
        return;
    }

    score::mw::log::LogInfo()
        << "[remote] StopOfferService begin "
        << key_.service_id << "/"
        << key_.instance_id;

    skeleton_.StopOfferService();

    {
        std::lock_guard<std::mutex> lock(
            delivery_mutex_);

        offered_ = false;
    }

    score::mw::log::LogInfo()
        << "[remote] StopOfferService complete "
        << key_.service_id << "/"
        << key_.instance_id;
}

bool RemoteServiceInstance::IsOffered() const noexcept
{
    std::lock_guard<std::mutex> lock(delivery_mutex_);

    return offered_;
}

score::Result<void> RemoteServiceInstance::ForwardEvent(EventId event, ByteView cdr)
{
    DeliveryAdmission admission(*this);

    if (!admission)
    {
        score::mw::log::LogDebug() << "[remote] Admission closed "
            << key_.service_id << "/" << key_.instance_id << ", event=" << event;

        return score::MakeUnexpected(Error::PreconditionNotMet);
    }

    return ForwardAdmittedEvent(event, cdr);
}

score::Result<void> RemoteServiceInstance::ForwardAdmittedEvent(EventId event, ByteView cdr)
{
    const auto it = events_.find(event);

    if (it == events_.end())
    {
        return score::MakeUnexpected(Error::EventNotFound);
    }

    const auto &context = it->second;

    if (!cdr.data || cdr.size < kCdrEncapsulationHeaderSize || cdr.size > context.max_serialized_size)
    {
        return score::MakeUnexpected(Error::BadParameter);
    }

    // Allocate a native LoLa sample slot; no intermediate native buffer.
    auto allocated = context.event->Allocate();

    if (!allocated.has_value())
    {
        score::mw::log::LogError() << "[remote] Allocate failed "
            << key_.service_id << "/" << key_.instance_id << ", event=" << event
            << ": " << allocated.error().Message();

        return score::Unexpected(allocated.error());
    }

    auto sample = std::move(allocated).value();
    auto decoded = serializer_.Deserialize(cdr, *context.type, sample.Get(), context.native_size);

    if (!decoded.has_value())
    {
        score::mw::log::LogError() << "[remote] Deserialize failed "
            << key_.service_id << "/" << key_.instance_id << ", event=" << event
            << ": " << decoded.error().Message();

        return decoded;
    }

    // The sample is destroyed before admission, including on every failure path.
    // Transfer sample ownership only after successful decoding.
    auto result = context.event->Send(std::move(sample));

    if (!result.has_value())
    {
        score::mw::log::LogError() << "[remote] Send failed "
            << key_.service_id << "/" << key_.instance_id << ", event=" << event
            << ": " << result.error().Message();
    }

    if (result.has_value())
    {
        score::mw::log::LogDebug() << "[remote] Send complete "
            << key_.service_id << "/" << key_.instance_id << ", event=" << event;
    }

    return result;
}

void RemoteServiceInstance::Shutdown() noexcept
{
    std::lock_guard<std::mutex> operation(operation_mutex_);

    {
        std::lock_guard<std::mutex> lock(delivery_mutex_);

        if (shutting_down_)
        {
            return;
        }

        shutting_down_ = true;
        accepting_delivery_ = false;
    }

    WithdrawLocked();
}
} // namespace dds_gateway::service
