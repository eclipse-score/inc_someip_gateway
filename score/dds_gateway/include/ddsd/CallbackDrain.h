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
#ifndef DDS_GATEWAY_DDSD_CALLBACK_DRAIN_H
#define DDS_GATEWAY_DDSD_CALLBACK_DRAIN_H

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include "score/dds_gateway/include/error/DdsGwError.h"
#include "score/result/result.h"

namespace dds_gateway::ddsd {

/**
 * @brief Bounded-lifetime admission guard for externally dispatched callbacks.
 *
 * @details The object is created during initialization and outlives every
 * callback context that references it. Callback threads use TryEnter()/Leave().
 * Shutdown calls StopAccepting(), disables the native callback source, then
 * WaitForDrain() before destroying callback contexts.
 *
 * The second admission check closes the race between StopAccepting() and
 * incrementing the in-flight counter. No heap allocation occurs in TryEnter()
 * or Leave(). The wait is not time bounded: a blocked callback still blocks
 * shutdown. Never call WaitForDrain() from inside an admitted callback.
 */
class CallbackDrain final {
public:
    CallbackDrain() = default;
    CallbackDrain(const CallbackDrain&) = delete;
    CallbackDrain& operator=(const CallbackDrain&) = delete;

    /** @return true if this callback has been admitted. */
    [[nodiscard]] bool TryEnter() noexcept {
        if (stopping_.load(std::memory_order_acquire)) return false;
        in_flight_.fetch_add(1U, std::memory_order_acq_rel);
        if (stopping_.load(std::memory_order_acquire)) {
            Leave();
            return false;
        }
        return true;
    }

    /** @brief Complete one successfully admitted callback. */
    void Leave() noexcept {
        if (in_flight_.fetch_sub(1U, std::memory_order_acq_rel) == 1U)
            cv_.notify_all();
    }

    /** @brief Reject new admissions; idempotent. */
    void StopAccepting() noexcept {
        stopping_.store(true, std::memory_order_release);
        cv_.notify_all();
    }

    /**
     * @brief Wait until all admitted callbacks complete.
     * @pre StopAccepting() has been called and the native callback source
     * has been disabled or otherwise guaranteed not to start a new dispatch.
     * @warning Do not hold locks needed by callbacks while waiting.
     * @return Result indicating success or ShutdownFailed on timeout.
     */
    score::Result<void> WaitForDrain(
        //todo: consider a timeout to avoid deadlock if a callback is blocked on a lock
        std::chrono::milliseconds timeout = std::chrono::milliseconds(5000)) noexcept {
        std::unique_lock<std::mutex> lock(mutex_);
        if (cv_.wait_for(lock, timeout, [this] {
                return in_flight_.load(std::memory_order_acquire) == 0U;
            })) {
            return {};
        }
        return score::MakeUnexpected(::dds::DdsGwError::ShutdownFailed);
    }

private:
    std::atomic<bool> stopping_{false};
    std::atomic<std::uint32_t> in_flight_{0U};
    std::mutex mutex_;
    std::condition_variable cv_;
};

/** @brief RAII release of an admitted callback; non-owning. */
class CallbackAdmission final {
public:
    explicit CallbackAdmission(CallbackDrain& drain) noexcept
        : drain_(&drain), admitted_(drain.TryEnter()) {}
    ~CallbackAdmission() noexcept { if (admitted_) drain_->Leave(); }
    CallbackAdmission(const CallbackAdmission&) = delete;
    CallbackAdmission& operator=(const CallbackAdmission&) = delete;
    [[nodiscard]] explicit operator bool() const noexcept { return admitted_; }
private:
    CallbackDrain* drain_;
    bool admitted_;
};

}  // namespace dds_gateway::ddsd
#endif  // DDS_GATEWAY_DDSD_CALLBACK_DRAIN_H
