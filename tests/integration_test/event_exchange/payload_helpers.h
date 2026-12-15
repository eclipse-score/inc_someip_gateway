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
#ifndef TESTS_INTEGRATION_TEST_EVENT_EXCHANGE_PAYLOAD_HELPERS_H
#define TESTS_INTEGRATION_TEST_EVENT_EXCHANGE_PAYLOAD_HELPERS_H

// The PingBody layout is mirrored by event_exchange/someip_peer.py.

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>

#include "tests/integration_test/event_exchange/service_interface.h"

namespace score::event_exchange {

// Fixed marker. Present in every valid payload; the receiver uses it as the
// first filter before the byte-for-byte comparison.
constexpr std::uint64_t kPayloadMarker{0x4558'4348'1700'B1D6ULL};

// Deterministic 64-byte user payload. The counter distinguishes consecutive
// samples; the padding is a pure function of the counter so sender and
// receiver can reproduce it independently and memcmp it.
struct PingBody {
    std::uint64_t marker;
    std::uint64_t counter;
    std::array<std::byte, 48> padding;
};
static_assert(sizeof(PingBody) == 64, "PingBody byte layout must be stable across the wire");

constexpr std::size_t kPingBodySize{sizeof(PingBody)};

constexpr PingBody make_body(std::uint64_t counter) noexcept {
    PingBody body{};
    body.marker = kPayloadMarker;
    body.counter = counter;
    for (std::size_t i = 0; i < body.padding.size(); ++i) {
        body.padding[i] = static_cast<std::byte>((counter + i) & 0xFFU);
    }
    return body;
}

inline void fill_sample(PingPayload& sample, std::uint64_t counter) noexcept {
    const auto body = make_body(counter);
    sample.size = kPingBodySize;
    std::memcpy(sample.data, &body, kPingBodySize);
}

inline std::optional<std::uint64_t> matched_expected_counter(
    const PingPayload& sample, std::uint64_t expected_counter) noexcept {
    if (sample.size != kPingBodySize) {
        return std::nullopt;
    }
    PingBody observed{};
    std::memcpy(&observed, sample.data, kPingBodySize);
    if (observed.marker != kPayloadMarker) {
        return std::nullopt;
    }
    const auto expected = make_body(expected_counter);
    if (std::memcmp(&observed, &expected, kPingBodySize) != 0) {
        return std::nullopt;
    }
    return expected_counter;
}

}  // namespace score::event_exchange

#endif  // TESTS_INTEGRATION_TEST_EVENT_EXCHANGE_PAYLOAD_HELPERS_H
