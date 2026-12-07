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
#ifndef DDS_GATEWAY_TEST_INTEGRATION_TEST_LOCAL_SERVICE_PROBE_INTERFACE_H
#define DDS_GATEWAY_TEST_INTEGRATION_TEST_LOCAL_SERVICE_PROBE_INTERFACE_H

#include <score/mw/com/types.h>

#include <cstdint>

namespace dds_gateway::integration_test {

struct DoorStatus
{
    std::uint8_t door_id;
    bool is_open;
};

/// Members of 1, 2, 4 and 8 bytes, so that the native layout has padding before u32, u16 and
/// u64, and 7 bytes of trailing padding. Must match "AlignmentProbe" in the gateway configuration.
struct AlignmentProbe
{
    std::uint8_t u8_first;   // offset 0
    std::uint32_t u32;       // offset 4
    std::uint8_t u8_second;  // offset 8
    std::uint16_t u16;       // offset 10
    std::uint64_t u64;       // offset 16
    bool flag;               // offset 24; sizeof 32
};

static_assert(sizeof(AlignmentProbe) == 32U, "the test computes this layout itself");

/// One service with two events of different types.
template <typename Trait>
class ProbeServiceInterface : public Trait::Base
{
  public:
    using Trait::Base::Base;
    typename Trait::template Event<DoorStatus> DoorEvent_{*this, "DoorEvent"};
    typename Trait::template Event<AlignmentProbe> ProbeEvent_{*this, "ProbeEvent"};
};

}  // namespace dds_gateway::integration_test

#endif  // DDS_GATEWAY_TEST_INTEGRATION_TEST_LOCAL_SERVICE_PROBE_INTERFACE_H
