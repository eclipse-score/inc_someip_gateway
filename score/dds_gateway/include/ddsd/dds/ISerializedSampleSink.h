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

#ifndef DDS_GATEWAY_ISERIALIZED_SAMPLE_SINK_H
#define DDS_GATEWAY_ISERIALIZED_SAMPLE_SINK_H

#include <cstddef>
#include "score/dds_gateway/include/ddsd/dds/DdsStatus.h"
namespace dds
{
    class ISerializedSampleSink
    {
    public:
        struct Buffer
        {
            std::byte *data{nullptr};
            std::size_t capacity{0};
        };
        virtual ~ISerializedSampleSink() = default;
        virtual DdsStatus Acquire(std::size_t bytes, Buffer &out) noexcept = 0;
        virtual DdsStatus Commit(std::size_t bytes) noexcept = 0;
        virtual void Abort() noexcept = 0;
    };
}
#endif
