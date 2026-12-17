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
#ifndef DDS_GATEWAY_TYPES_TYPE_HELPERS_H
#define DDS_GATEWAY_TYPES_TYPE_HELPERS_H

#include <cstddef>
#include <limits>

namespace dds_gateway::dds {

constexpr bool CheckedAdd(
    std::size_t a,
    std::size_t b,
    std::size_t& out) noexcept
{
    if (b > std::numeric_limits<std::size_t>::max() - a) {
        return false;
    }

    out = a + b;
    return true;
}

constexpr bool CheckedAlign(
    std::size_t offset,
    std::size_t alignment,
    std::size_t& out) noexcept
{
    if (alignment == 0U ||
        (alignment & (alignment - 1U)) != 0U) {
        return false;
    }

    const auto rem = offset & (alignment - 1U);

    return CheckedAdd(
        offset,
        rem == 0U ? 0U : alignment - rem,
        out);
}

constexpr bool CheckedAlign4(
    std::size_t offset,
    std::size_t& out) noexcept
{
    return CheckedAlign(offset, 4U, out);
}

constexpr bool CheckedPlaceField(
    std::size_t& cursor,
    std::size_t alignment,
    std::size_t size,
    std::size_t& start) noexcept
{
    std::size_t aligned = 0U;
    std::size_t next = 0U;

    if (!CheckedAlign(cursor, alignment, aligned) ||
        !CheckedAdd(aligned, size, next)) {
        return false;
    }

    start = aligned;
    cursor = next;
    return true;
}

constexpr bool Fits(
    std::size_t offset,
    std::size_t size,
    std::size_t capacity) noexcept
{
    return offset <= capacity &&
           size <= capacity - offset;
}

} // namespace dds_gateway::dds

#endif // DDS_GATEWAY_TYPES_TYPE_HELPERS_H
