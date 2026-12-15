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
#ifndef TESTS_INTEGRATION_TEST_EVENT_EXCHANGE_SERVICE_INTERFACE_H
#define TESTS_INTEGRATION_TEST_EVENT_EXCHANGE_SERVICE_INTERFACE_H

#include <cstddef>
#include <string>
#include <string_view>

#include "score/mw/com/types.h"
#include "score/serializer/pre_serialized_data.h"

namespace score::event_exchange {

// mw::com instance specifiers — must match the serviceInstances entries in the
// per-process mw_com_config.json files.
constexpr std::string_view kTxInstanceSpecifier{"/event_exchange/tx"};
constexpr std::string_view kRxInstanceSpecifier{"/event_exchange/rx"};

// Event name — must match the eventName in both mw_com_config.json and the
// event_name in mw_someip_config.json.
constexpr std::string_view kEventName{"ping"};

// Maximum payload bytes on the SOME/IP wire. Must equal the max_message_size
// field in the NullSerializerConfig for both the TX and RX service events.
constexpr std::size_t kMaxMessageSize{256};

// mw::com event type for both TX and RX. The serializer consumes this layout
// directly: it reads `size` and copies `size` bytes from `data` onto the wire
// on the send side, and inversely on the receive side.
using PingPayload = score::someip_gateway::serializer::PreSerializedData<kMaxMessageSize>;

template <typename Trait>
class PingService : public Trait::Base {
   public:
    using Trait::Base::Base;
    typename Trait::template Event<PingPayload> ping_{*this, std::string{kEventName}};
};

using PingServiceSkeleton = score::mw::com::AsSkeleton<PingService>;
using PingServiceProxy = score::mw::com::AsProxy<PingService>;

}  // namespace score::event_exchange

#endif  // TESTS_INTEGRATION_TEST_EVENT_EXCHANGE_SERVICE_INTERFACE_H
