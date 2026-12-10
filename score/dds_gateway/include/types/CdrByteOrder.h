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
#ifndef DDSGATEWAY_TYPES_CDRBYTEORDER_H
#define DDSGATEWAY_TYPES_CDRBYTEORDER_H

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace dds_gateway::dds::detail {
#if defined(__BYTE_ORDER__) && defined(__ORDER_LITTLE_ENDIAN__) && defined(__ORDER_BIG_ENDIAN__)
#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
constexpr bool kHostLittleEndian = true;
#elif __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
constexpr bool kHostLittleEndian = false;
#else
#error "Unsupported byte order"
#endif
#elif defined(_WIN32)
constexpr bool kHostLittleEndian = true;
#else
#error "@todo Configure host byte order for this embedded toolchain"
#endif

constexpr std::uint16_t Swap16(std::uint16_t v) noexcept {
    return static_cast<std::uint16_t>((v >> 8U) | (v << 8U));
}
inline std::uint32_t Swap32(std::uint32_t v) noexcept {
#if defined(__GNUC__) || defined(__clang__)
    return __builtin_bswap32(v);
#else
    return ((v & 0x000000FFU) << 24U) | ((v & 0x0000FF00U) << 8U) |
           ((v & 0x00FF0000U) >> 8U) | ((v & 0xFF000000U) >> 24U);
#endif
}
inline std::uint64_t Swap64(std::uint64_t v) noexcept {
#if defined(__GNUC__) || defined(__clang__)
    return __builtin_bswap64(v);
#else
    return (static_cast<std::uint64_t>(Swap32(static_cast<std::uint32_t>(v))) << 32U) |
            Swap32(static_cast<std::uint32_t>(v >> 32U));
#endif
}
// Precondition: width is exactly 1, 2, 4 or 8; source/destination do not overlap.
inline void CopyScalar(const std::uint8_t* src, std::uint8_t* dst,
                       std::size_t width, bool swap) noexcept {
    if (!swap || width == 1U) { std::memcpy(dst, src, width); return; }
    switch (width) {
    case 2U: {
        std::uint16_t v; std::memcpy(&v, src, sizeof(v)); v=Swap16(v);
        std::memcpy(dst, &v, sizeof(v)); break;
    }
    case 4U: {
        std::uint32_t v; std::memcpy(&v, src, sizeof(v)); v=Swap32(v);
        std::memcpy(dst, &v, sizeof(v)); break;
    }
    case 8U: {
        std::uint64_t v; std::memcpy(&v, src, sizeof(v)); v=Swap64(v);
        std::memcpy(dst, &v, sizeof(v)); break;
    }
    default: break; // caller must validate width
    }
}
inline void WriteU32(std::uint8_t* out, std::uint32_t v, bool wire_little) noexcept {
    if (wire_little != kHostLittleEndian) v=Swap32(v);
    std::memcpy(out, &v, sizeof(v));
}
inline std::uint32_t ReadU32(const std::uint8_t* in, bool wire_little) noexcept {
    std::uint32_t v; std::memcpy(&v, in, sizeof(v));
    return wire_little != kHostLittleEndian ? Swap32(v) : v;
}
} // namespace dds_gateway::dds::detail

#endif // DDSGATEWAY_TYPES_CDRBYTEORDER_H
