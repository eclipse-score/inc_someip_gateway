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
#ifndef DDS_GATEWAY_DDSD_DDSD_RUNTIME_H
#define DDS_GATEWAY_DDSD_DDSD_RUNTIME_H

#include <condition_variable>
#include <mutex>
#include <exception>
#include <memory>
#include "score/dds_gateway/include/configparser/Config.h"
#include "score/dds_gateway/include/runtime/RuntimeCapacity.h"
#include "score/dds_gateway/include/ddsd/DdsPublishService.h"
#include "score/dds_gateway/include/ddsd/DdsSubscribeService.h"
#include "score/dds_gateway/include/ddsd/DdsdTopology.h"
#include "score/dds_gateway/include/ddsd/admin/AdminTopicPublisher.h"
#include "score/dds_gateway/include/ddsd/admin/AdminTopicSubscriber.h"
#include "score/dds_gateway/include/ddsd/admin/DdsServiceAvailabilityRegistry.h"
#include "score/dds_gateway/include/network/SocomTransport.h"
#include "score/dds_gateway/include/types/TypeRegistry.h"
#include "score/result/result.h"

namespace dds_gateway::ddsd {

/**
 * @brief Coordinates DDSD startup, SOCom callbacks and orderly shutdown.
 *
 * @details Uses the same config::ParsedConfig, network::TransportConfig and
 * network::SocomTransport as gatewayd. No second IPC protocol or connector
 * configuration is introduced. Owns the DDS stack, participants, topics,
 * data route services, and explicit service discovery services.
 *
 * Startup: compile types; prepare DDS entities; prepare SOCom; register
 * callbacks; start SOCom. DDS entities are created even if gatewayd is down.
 *
 * Shutdown: stop transport ingress; disable native DDS reader callbacks;
 * drain service callback admissions; release DDS entities; release SOCom.
 * Never wait for a callback while holding a mutex required by that callback.
 */
class DdsdRuntime final {
public:
    /**
     * @brief Build an inactive DDSD runtime from validated shared config.
     * @param config Shared parsed config, retained by value/move by owner.
     * @param stack DDS backend, ownership transferred to runtime.
     * @param capacity Finalized gateway runtime capacity.
     * @return Prepared runtime or initialization error.
     */
    static score::Result<std::unique_ptr<DdsdRuntime>> Create(
        const config::ParsedConfig& config, std::unique_ptr<dds::IDdsStack> stack,
        runtime::RuntimeCapacity capacity);

    /** @brief Register callbacks and start transport; does not await gatewayd. */
    score::Result<void> Start();

    /**
     * @brief Idempotent shutdown. First reject new SOCom callbacks, then
     * quiesce DDS readers and drain application callback state.
     * @return Error if safe quiescence fails; do not destroy callback targets.
     */
    score::Result<void> StopAndDrain();
    ~DdsdRuntime() noexcept;
    DdsdRuntime(const DdsdRuntime&) = delete;
    DdsdRuntime& operator=(const DdsdRuntime&) = delete;

    const runtime::RuntimeCapacity& Capacity() const noexcept {
        return capacity_;
    }

private:
    explicit DdsdRuntime(runtime::RuntimeCapacity capacity)
        : capacity_(capacity) {}
    // Only one caller owns shutdown. Other callers wait for completion,
    // because joining the same worker or releasing SOCom twice is unsafe.
    enum class Lifecycle { kPrepared, kStarting, kRunning, kStopping, kStopped, kFailed };
    std::mutex lifecycle_mutex_;
    std::condition_variable lifecycle_cv_;
    Lifecycle lifecycle_{Lifecycle::kPrepared};
    bool shutdown_succeeded_{false};
    // DDS topic type metadata must outlive every topic and participant.
    dds_gateway::dds::TypeRegistry type_registry_{};
    runtime::RuntimeCapacity capacity_{};
    std::unique_ptr<dds::IDdsStack> stack_;
    DomainMap domains_;
    TopicMap topics_;
    std::unique_ptr<network::SocomTransport> transport_;
    std::unique_ptr<DdsPublishService> publisher_;
    std::unique_ptr<DdsSubscribeService> subscriber_;
    admin::AdminTopicContextMap admin_topics_;
    admin::ServiceAvailabilityRegistry availability_registry_;
    std::unique_ptr<admin::AdminTopicPublisher> admin_publisher_;
    std::unique_ptr<admin::AdminTopicSubscriber> admin_subscriber_;
};
}  // namespace dds_gateway::ddsd
#endif  // DDS_GATEWAY_DDSD_DDSD_RUNTIME_H
