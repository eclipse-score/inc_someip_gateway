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

#ifndef DDS_GATEWAY_CYCLONE_DDS_DISPATCHER_H
#define DDS_GATEWAY_CYCLONE_DDS_DISPATCHER_H
#include <array>
#include <condition_variable>
#include <atomic>
#include <cstddef>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>
#include <dds/dds.h>
#include "score/result/result.h"

namespace dds::cyclonedds
{
    class CycloneDdsDataReader;
    class CycloneDdsDispatcher final
    {
    public:
        explicit CycloneDdsDispatcher(dds_entity_t participant) noexcept;
        ~CycloneDdsDispatcher() noexcept;
        score::Result<void> Register(CycloneDdsDataReader &reader);
        void Unregister(CycloneDdsDataReader &reader) noexcept;
        score::Result<void> Start();
        score::Result<void> StopAndDrain();

    private:
        struct Entry
        {
            CycloneDdsDataReader *reader;
            dds_entity_t condition;
            dds_entity_t handle;
        };
        void Run() noexcept;
        dds_entity_t waitset_{DDS_ENTITY_NIL};
        // Attached guard condition wakes an otherwise indefinitely blocked WaitSet.
        dds_entity_t stop_guard_{DDS_ENTITY_NIL};
        std::vector<Entry> readers_;
        std::mutex mutex_;
        std::thread worker_;
        std::atomic<bool> stopping_{true};
        // Only one StopAndDrain caller joins; others wait for the result.
        std::condition_variable lifecycle_cv_;
        bool joining_{false};
        bool started_{false};
        std::vector<dds_attach_t> triggered_;
    };
}
#endif
