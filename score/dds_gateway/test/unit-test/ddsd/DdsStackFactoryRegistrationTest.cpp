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

#include "score/dds_gateway/include/ddsd/dds/factory/DdsStackFactory.h"

namespace dds_gateway::ddsd::test {


TEST(DdsStackFactoryRegistrationTest, CycloneDdsStackSelfRegisters) {
    auto stack = ::dds::create_dds_stack();
    EXPECT_NE(stack, nullptr);
}

} // namespace dds_gateway::ddsd::test
