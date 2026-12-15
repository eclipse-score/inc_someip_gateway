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
#include "score/dds_gateway/include/network/TransportSample.h"

#include <utility>

namespace dds_gateway::network
{

TransportSample::TransportSample(
    Payload&& payload,
    void* owner,
    ReleaseFunction release,
    ServiceIndex service_index,
    service::EventId event,
    std::uint64_t generation) noexcept
    : payload_{std::move(payload)},
      owner_{owner},
      release_{release},
      service_index_{service_index},
      event_{event},
      generation_{generation}
{
}

TransportSample::TransportSample(
    TransportSample&& other) noexcept
    : payload_{std::move(other.payload_)},
      owner_{std::exchange(other.owner_, nullptr)},
      release_{std::exchange(other.release_, nullptr)},
      service_index_{other.service_index_},
      event_{other.event_},
      generation_{other.generation_}
{
    // The moved-from object must not retain payload
    // ownership or release the transferred lease.
    other.payload_.reset();
}

TransportSample& TransportSample::operator=(
    TransportSample&& other) noexcept
{
    if (this == &other)
    {
        return *this;
    }

    // Release any payload and lease currently owned
    // by this object before acquiring another one.
    Reset();

    // A moved-from sample may contain no payload.
    if (other.payload_.has_value())
    {
        payload_.emplace(
            std::move(*other.payload_));
    }

    owner_ = std::exchange(
        other.owner_, nullptr);

    release_ = std::exchange(
        other.release_, nullptr);

    service_index_ = other.service_index_;
    event_ = other.event_;
    generation_ = other.generation_;

    other.payload_.reset();

    return *this;
}

TransportSample::~TransportSample() noexcept
{
    Reset();
}

bool TransportSample::IsValid() const noexcept
{
    return payload_.has_value() &&
           owner_ != nullptr &&
           release_ != nullptr;
}

void TransportSample::Reset() noexcept
{
    // Step 1:
    // Release the writable SOCom payload while its
    // shared memory slot manager is still alive.
    payload_.reset();

    // Step 2:
    // Clear ownership before invoking the release
    // callback, preventing repeated lease release.
    void* const owner =
        std::exchange(owner_, nullptr);

    const ReleaseFunction release =
        std::exchange(release_, nullptr);

    // Step 3:
    // Release the transport lifetime lease only
    // after the payload has been destroyed.
    if ((owner != nullptr) &&
        (release != nullptr))
    {
        release(owner);
    }
}

} // namespace dds_gateway::network
