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

#include "score/dds_gateway/include/ddsd/dds/adapter/cyclonedds/CycloneDdsDispatcher.h"
#include "score/dds_gateway/include/ddsd/dds/adapter/cyclonedds/CycloneDdsDataReader.h"
#include "score/dds_gateway/include/error/DdsGwError.h"
#include "score/mw/log/logging.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <string_view>
#include <exception>

namespace dds::cyclonedds
{
    CycloneDdsDispatcher::CycloneDdsDispatcher(dds_entity_t participant) noexcept
        : waitset_(dds_create_waitset(participant)) {
            if (waitset_ < 0) return;
            stop_guard_ = dds_create_guardcondition(participant);
            if (stop_guard_ < 0 ||
                dds_waitset_attach(waitset_, stop_guard_, static_cast<dds_attach_t>(0U)) < 0) {
                // Initialization is incomplete; Start() must reject this dispatcher.
                if (stop_guard_ >= 0) dds_delete(stop_guard_);
                stop_guard_ = DDS_ENTITY_NIL;
                dds_delete(waitset_);
                 waitset_ = DDS_ENTITY_NIL;
            }
        }
    CycloneDdsDispatcher::~CycloneDdsDispatcher() noexcept
    {
        auto result = StopAndDrain();
        if (!result.has_value())
            // A live worker may still hold reader/context pointers. Destroying
            // them would be undefined behavior. Fail-stop rather than UAF.
            std::terminate(); // Never destroy a live worker.
        std::lock_guard<std::mutex> lock(mutex_);
        for (const auto &entry : readers_)
        {
            dds_waitset_detach(waitset_, entry.condition);
            dds_waitset_detach(waitset_, entry.handle);
            dds_delete(entry.condition);
        }
        if (waitset_ >= 0 && stop_guard_ >= 0) {
        dds_waitset_detach(waitset_, stop_guard_);
        }
        if (stop_guard_ >= 0) dds_delete(stop_guard_);
        if (waitset_ >= 0)
            dds_delete(waitset_);
    }

    score::Result<void> CycloneDdsDispatcher::Register(CycloneDdsDataReader &reader)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (started_ || waitset_ < 0)
            return score::MakeUnexpected(dds::DdsGwError::PreconditionNotMet);
        const auto handle = reader.NativeHandle();
        const auto condition = dds_create_readcondition(handle, DDS_NOT_READ_SAMPLE_STATE | DDS_ANY_VIEW_STATE | DDS_ANY_INSTANCE_STATE);
        if (condition < 0)
            return score::MakeUnexpected(dds::DdsGwError::OutOfResources);
        const auto index = readers_.size();
        const auto rc = dds_waitset_attach(waitset_, condition, static_cast<dds_attach_t>(2U * index + 1U));
        if (rc < 0)
        {
            dds_delete(condition);
            return score::MakeUnexpected(dds::DdsGwError::BadParameter);
        }
        const auto mask = dds_set_status_mask(handle, DDS_LIVELINESS_CHANGED_STATUS);
        if (mask < 0)
        {
            dds_waitset_detach(waitset_, condition);
            dds_delete(condition);
            return score::MakeUnexpected(dds::DdsGwError::BadParameter);
        }
        const auto status_rc = dds_waitset_attach(waitset_, handle, static_cast<dds_attach_t>(2U * index + 2U));
        if (status_rc < 0)
        {
            dds_waitset_detach(waitset_, condition);
            dds_delete(condition);
            return score::MakeUnexpected(dds::DdsGwError::BadParameter);
        }
        // Every configured (domain,event) reader is registered during Create(),
        // before Start(). Include the Admin Topic reader in this actual count.
        // Allocate WaitSet event storage only at initialization, never in Run().
        // Reserve both containers before changing their logical sizes, so an
        // allocation failure does not leave an attached but untracked reader.
        try {
            readers_.reserve(index + 1U);
            triggered_.resize((index + 1U) * 2U + 1U);
        } catch (...) {
            dds_waitset_detach(waitset_, handle);
            dds_waitset_detach(waitset_, condition);
            dds_delete(condition);
            return score::MakeUnexpected(dds::DdsGwError::OutOfResources);
        }
        readers_.push_back({&reader, condition, handle});
        return {};
    }

    void CycloneDdsDispatcher::Unregister(CycloneDdsDataReader &reader) noexcept
    {
        std::lock_guard<std::mutex> lock(mutex_);
        // Reader destruction while running is prohibited: StopAndDrain first.
        if (started_ || joining_)
        {
            // Deleting a registered reader while the worker may dereference it is a UAF.
            std::terminate();
        }
        for (auto &entry : readers_)
        {
            if (entry.reader == &reader)
            {
                dds_waitset_detach(waitset_, entry.condition);
                dds_waitset_detach(waitset_, entry.handle);
                dds_delete(entry.condition);
                entry.reader = nullptr;
                entry.condition = DDS_ENTITY_NIL;
                break;
            }
        }
    }

    score::Result<void> CycloneDdsDispatcher::Start()
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (started_ || joining_)
            return score::MakeUnexpected(dds::DdsGwError::PreconditionNotMet);
        if (waitset_ < 0 || stop_guard_ < 0)
            return score::MakeUnexpected(dds::DdsGwError::NotInitialized);
        if (dds_set_guardcondition(stop_guard_, false) < 0)
            return score::MakeUnexpected(dds::DdsGwError::BadParameter);
        // Freeze callback/sink configuration before any worker can dispatch.
        for (auto& entry:readers_) if (entry.reader) entry.reader->FreezeConfiguration();
        stopping_.store(false, std::memory_order_release);
        try
        {
            worker_ = std::thread([this]
                                  { Run(); });
        }
        catch (...)
        {
            stopping_.store(true, std::memory_order_release);
            return score::MakeUnexpected(dds::DdsGwError::OutOfResources);
        }
        started_ = true;
        return {};
    }

    score::Result<void> CycloneDdsDispatcher::StopAndDrain()
    {
        {
            std::unique_lock<std::mutex> lock(mutex_);
            // Concurrent Stop calls must not race on std::thread::join().
            // A second caller waits until the first has established quiescence.
            lifecycle_cv_.wait(lock, [this]
                               { return !joining_; });
            if (!started_)
                return {};
            joining_ = true;
            stopping_.store(true, std::memory_order_release);
        }
        // Setting a WaitSet's own trigger does not reliably wake an infinite wait
        // unless it is attached to itself. The attached guard condition is an
        // explicit wake-up source, so join cannot hang on an idle DDS domain.
        const auto wake = dds_set_guardcondition(stop_guard_, true);
        if (wake < 0)
        {
            std::lock_guard<std::mutex> lock(mutex_);
            joining_ = false;
            lifecycle_cv_.notify_all();
            // The worker may remain blocked. Caller must retain dispatcher;
            // its destructor terminates rather than permitting use-after-free.
            return score::MakeUnexpected(dds::DdsGwError::BadParameter);
        }
        if (worker_.joinable()) {
            // StopAndDrain must only be called by the runtime/shutdown owner,
            // never from this worker (self-join would deadlock/throw).
            if (worker_.get_id() == std::this_thread::get_id()) std::terminate();
            worker_.join();
        }
        {
            std::lock_guard<std::mutex> lock(mutex_);
            started_ = false;
            joining_ = false;
        }
        lifecycle_cv_.notify_all();
        return {};
    }

    void CycloneDdsDispatcher::Run() noexcept
    {
        // Trigger storage was sized while readers were registered, before Start().
        while (!stopping_.load(std::memory_order_acquire))
        {
            const auto count = dds_waitset_wait(waitset_, triggered_.data(), triggered_.size(), DDS_INFINITY);
            if (stopping_.load(std::memory_order_acquire))
                break;
            if (count < 0)
            {
                score::mw::log::LogError() << "DDS WaitSet wait failed: " << count;
                // Fail-stop policy selected for this DDSD revision. Continuing
                // would leave DdsdRuntime reporting Running without DDS ingress.
                // TODO(DDSD): propagate the worker error to DdsdRuntime, trigger
                // controlled application shutdown there, and let the process
                // supervisor apply its restart policy. Never join this thread
                // from its own failure callback.
                std::terminate();
            }
            score::mw::log::LogInfo() << "[CycloneDdsDispatcher] WaitSet awakened, count=" << count;
            for (dds_return_t i = 0; i < count; ++i)
            {
                if (stopping_.load(std::memory_order_acquire))
                    break;
                const auto tag = static_cast<std::size_t>(triggered_[static_cast<std::size_t>(i)]);
                score::mw::log::LogInfo() << "[CycloneDdsDispatcher] triggered tag=" << tag;
                if (tag == 0U)
                    continue;
                const auto index = (tag - 1U) / 2U;
                // No registrations change while the worker is active.
                if (index >= readers_.size() || !readers_[index].reader)
                    continue;
                if ((tag & 1U) != 0U)
                    readers_[index].reader->DispatchData();
                else
                    readers_[index].reader->DispatchLiveliness();
            }
        }
    }
}
