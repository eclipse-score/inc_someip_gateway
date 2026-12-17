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
#include <gtest/gtest.h>

#include "score/dds_gateway/include/network/TransportConfig.h"
#include "score/dds_gateway/include/types/TypeRegistry.h"
#include "score/dds_gateway/include/types/IDataType.h"

namespace dds_gateway::network::test {

TEST(TransportConfigTest, DefaultValuesMatchV2Specification) {
    TransportConfig config;
    EXPECT_EQ(config.channel_name, "dds_gateway_ipc");
    EXPECT_EQ(config.max_ipc_message_bytes, 32768U);
    EXPECT_EQ(config.min_slots_per_service, 2U);
    EXPECT_EQ(config.max_slots_per_service, 256U);
    EXPECT_EQ(config.max_total_shm_bytes, 0U);
}

TEST(TypeSizeBoundsTest, OnlyNativeBytesAndRepresentationFlagsRemain) {
    dds_gateway::dds::TypeSizeBounds bounds{};
    bounds.native_bytes = 128U;
    bounds.supports_xcdr1 = true;
    bounds.supports_xcdr2 = false;

    EXPECT_EQ(bounds.native_bytes, 128U);
    EXPECT_TRUE(bounds.supports_xcdr1);
    EXPECT_FALSE(bounds.supports_xcdr2);
}

} // namespace dds_gateway::network::test
