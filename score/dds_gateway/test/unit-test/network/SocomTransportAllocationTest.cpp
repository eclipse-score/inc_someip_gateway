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
// Slice 4 (v2 interfaces): once warmed up, sending a sample (Allocate() + SendSample()) uses no
// heap memory on the sending thread.
//
// This file replaces the global operator new of the WHOLE test program. The replacement counts
// only the calls made on the current thread while counting is switched on, so the binding's
// threads and the peer's receive path in the same program are not counted.
//
// All plain, array and nothrow forms of operator new and operator delete are replaced, so every
// allocation they make is a malloc() and every release is a free(). If only some forms were
// replaced, memory from a form that is not replaced (for example new (std::nothrow), which
// std::stable_sort in gtest uses) would reach the replaced operator delete, and ASAN would report
// alloc-dealloc-mismatch. The aligned forms are not replaced: their new and delete stay a pair.

#include "score/dds_gateway/test/unit-test/network/SocomTransportTestUtils.h"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <new>
#include <utility>
#include <vector>

namespace
{
thread_local bool t_count_allocations{false};
thread_local std::size_t t_allocations{0U};

/// Used by every replaced operator new: counts the call and returns nullptr if there is no memory.
void* CountedMalloc(std::size_t size) noexcept
{
    if (t_count_allocations)
    {
        ++t_allocations;
    }
    return std::malloc((size == 0U) ? 1U : size);
}

void* CountedMallocOrThrow(std::size_t size)
{
    void* const memory = CountedMalloc(size);
    if (memory == nullptr)
    {
        throw std::bad_alloc{};
    }
    return memory;
}
}  // namespace

void* operator new(std::size_t size)
{
    return CountedMallocOrThrow(size);
}

void* operator new[](std::size_t size)
{
    return CountedMallocOrThrow(size);
}

void* operator new(std::size_t size, const std::nothrow_t& /*tag*/) noexcept
{
    return CountedMalloc(size);
}

void* operator new[](std::size_t size, const std::nothrow_t& /*tag*/) noexcept
{
    return CountedMalloc(size);
}

void operator delete(void* memory) noexcept
{
    std::free(memory);
}

void operator delete[](void* memory) noexcept
{
    std::free(memory);
}

void operator delete(void* memory, std::size_t /*size*/) noexcept
{
    std::free(memory);
}

void operator delete[](void* memory, std::size_t /*size*/) noexcept
{
    std::free(memory);
}

void operator delete(void* memory, const std::nothrow_t& /*tag*/) noexcept
{
    std::free(memory);
}

void operator delete[](void* memory, const std::nothrow_t& /*tag*/) noexcept
{
    std::free(memory);
}

namespace dds_gateway::network::test
{
namespace
{

/// Holds all `count` slots of `index` at once, so each slot number is allocated; false if a slot
/// is still in use (for example not yet given back by the receiver).
bool AllocateEverySlot(SocomTransport& sender,
                       ServiceIndex index,
                       service::EventId event,
                       std::size_t count,
                       std::vector<TransportSender::Sample>& samples)
{
    samples.clear();
    for (std::size_t i = 0U; i < count; ++i)
    {
        auto sample = sender.Allocate(index, event);
        if (!sample.has_value())
        {
            samples.clear();
            return false;
        }
        samples.push_back(std::move(sample).value());
    }
    return true;
}

TEST(SocomTransportAllocation, ASendUsesNoHeapMemoryOnceEverySlotWasUsed)
{
    // The binding keeps a table indexed by slot number and grows it the first time a slot number
    // is sent. So the warm-up sends from EVERY slot once; after that, the startup cost is paid.
    constexpr service::EventId kDoorStatus = 1U;
    constexpr std::size_t kSlots = 16U;
    constexpr int kMeasuredSends = 8;  // fewer than kSlots: no send waits for a slot to come back
    auto setup = MakeTestSetup();
    setup.config.local_services[1].events[0].queue_depth = static_cast<std::uint32_t>(kSlots);  // rear_door
    HandlerCounts ddsd_counts;
    HandlerCounts gatewayd_counts;
    const auto pair = StartLinkedPair(MakeTestConfig(), ddsd_counts, gatewayd_counts, setup);
    ASSERT_NE(pair.gatewayd, nullptr);
    ASSERT_TRUE(OfferAndWaitForSubscriber(*pair.gatewayd, kRearDoor, kDoorStatus));
    const auto cdr = Pattern(kDoorStatusBytes);  // created before counting starts
    std::vector<TransportSender::Sample> samples;
    samples.reserve(kSlots);

    // Warm-up: hold all slots, then send each of them.
    ASSERT_TRUE(WaitUntil([&]() { return AllocateEverySlot(*pair.gatewayd, kRearDoor, kDoorStatus, kSlots, samples); },
                          kLinkTimeout));
    for (auto& sample : samples)
    {
        std::memcpy(sample.wdata().data() + kMessageHeaderBytes, cdr.data(), cdr.size());
        ASSERT_TRUE(pair.gatewayd->SendSample(kRearDoor, kDoorStatus, std::move(sample), cdr.size()).has_value());
    }
    ASSERT_TRUE(WaitUntil([&]() { return ddsd_counts.data.load() == static_cast<int>(kSlots); }, kLinkTimeout));
    // Every slot is back in the pool (the receiver has released them all).
    ASSERT_TRUE(WaitUntil([&]() { return AllocateEverySlot(*pair.gatewayd, kRearDoor, kDoorStatus, kSlots, samples); },
                          kLinkTimeout));
    samples.clear();

    std::size_t allocations{0U};
    for (int i = 0; i < kMeasuredSends; ++i)
    {
        t_allocations = 0U;
        t_count_allocations = true;
        const bool sent = SendCdr(*pair.gatewayd, kRearDoor, kDoorStatus, cdr).has_value();
        t_count_allocations = false;
        ASSERT_TRUE(sent);
        allocations += t_allocations;
    }

    EXPECT_EQ(allocations, 0U);
    EXPECT_TRUE(WaitUntil([&]() { return ddsd_counts.data.load() == (static_cast<int>(kSlots) + kMeasuredSends); },
                          kLinkTimeout));
}

}  // namespace
}  // namespace dds_gateway::network::test
