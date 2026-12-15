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
#ifndef DDS_GATEWAY_TEST_SCENARIOS_MULTI_SERVICES_INTERFACE_H
#define DDS_GATEWAY_TEST_SCENARIOS_MULTI_SERVICES_INTERFACE_H

#include <cstdint>
#include "score/mw/com/types.h"

namespace com::example {

struct DoorStatus {
    std::uint8_t door_id;
    bool is_open;
};

struct WindowStatus {
    std::uint8_t window_id;
    bool is_open;
};

template <typename Trait>
class DoorServiceInterface : public Trait::Base {
  public:
    using Trait::Base::Base;
    typename Trait::template Event<DoorStatus> DoorEvent_{*this, "DoorEvent"};
};

template <typename Trait>
class WindowServiceInterface : public Trait::Base {
  public:
    using Trait::Base::Base;
    typename Trait::template Event<WindowStatus> WindowEvent_{*this, "WindowEvent"};
};

}  // namespace com::example

#endif  // DDS_GATEWAY_TEST_SCENARIOS_MULTI_SERVICES_INTERFACE_H
