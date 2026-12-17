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

#ifndef DDS_GATEWAY_SOCOM_SAMPLE_SINK_H
#define DDS_GATEWAY_SOCOM_SAMPLE_SINK_H

#include <optional>
#include <utility>
#include "score/dds_gateway/include/ddsd/dds/ISerializedSampleSink.h"
#include "score/dds_gateway/include/network/TransportSender.h"
#include "score/dds_gateway/include/network/GatewayTransport.h"

namespace dds_gateway::ddsd
{
    class SocomSampleSink final : public ::dds::ISerializedSampleSink
    {
    public:
        SocomSampleSink(network::TransportSender &sender, network::ServiceIndex index, service::EventId event) noexcept
            : sender_(sender), index_(index), event_(event) {}
        ~SocomSampleSink() override { Abort(); }
        dds::DdsStatus Acquire(std::size_t bytes, Buffer &out) noexcept override
        {
            out = {};
            if (sample_)
                return ::dds::DdsStatus::PreconditionNotMet;
            auto maximum = sender_.MaxPayloadBytes(index_);
            if (!maximum.has_value() || bytes > maximum.value())
                return ::dds::DdsStatus::OutOfResources;
            auto allocated = sender_.Allocate(index_, event_);
            if (!allocated.has_value())
                return ::dds::DdsStatus::OutOfResources;
            sample_.emplace(std::move(allocated).value());
            auto span = sample_->wdata();
            constexpr std::size_t header = sizeof(network::MessageHeader);
            if (!span.data() || span.size() < header || bytes > span.size() - header)
            {
                Abort();
                return ::dds::DdsStatus::OutOfResources;
            }
            expected_ = bytes;
            out.data = span.data() + header;
            out.capacity = span.size() - header;
            return ::dds::DdsStatus::Ok;
        }
        ::dds::DdsStatus Commit(std::size_t bytes) noexcept override
        {
            if (!sample_ || bytes != expected_)
            {
                Abort();
                return ::dds::DdsStatus::BadParameter;
            }
            auto result = sender_.SendSample(index_, event_, std::move(*sample_), bytes);
            sample_.reset();
            expected_ = 0;
            return result.has_value() ? ::dds::DdsStatus::Ok : ::dds::DdsStatus::Error;
        }
        void Abort() noexcept override
        {
            sample_.reset();
            expected_ = 0;
        }

    private:
        network::TransportSender &sender_;
        network::ServiceIndex index_;
        service::EventId event_;
        std::optional<network::TransportSender::Sample> sample_;
        std::size_t expected_{0};
    };
}
#endif
