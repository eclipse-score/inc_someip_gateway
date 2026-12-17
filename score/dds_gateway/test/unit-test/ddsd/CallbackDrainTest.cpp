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
#include <thread>
#include <chrono>

#include "score/dds_gateway/include/ddsd/CallbackDrain.h"

namespace dds_gateway::ddsd::test {

TEST(CallbackDrainTest, BasicAdmissionAndDrain) {
    CallbackDrain drain;

    EXPECT_TRUE(drain.TryEnter());
    drain.Leave();

    drain.StopAccepting();
    EXPECT_FALSE(drain.TryEnter());

    auto result = drain.WaitForDrain(std::chrono::milliseconds(100));
    EXPECT_TRUE(result.has_value());
}

TEST(CallbackDrainTest, DrainTimesOutWhenInFlight) {
    CallbackDrain drain;

    EXPECT_TRUE(drain.TryEnter());

    drain.StopAccepting();

    // With 1 callback still in flight, WaitForDrain should time out.
    auto result = drain.WaitForDrain(std::chrono::milliseconds(50));
    EXPECT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), ::dds::DdsGwError::ShutdownFailed);

    drain.Leave();

    // After leaving, WaitForDrain should succeed.
    auto retry = drain.WaitForDrain(std::chrono::milliseconds(50));
    EXPECT_TRUE(retry.has_value());
}

TEST(CallbackDrainTest, RAIIAdmissionGuard) {
    CallbackDrain drain;

    {
        CallbackAdmission admission(drain);
        EXPECT_TRUE(static_cast<bool>(admission));
    }

    drain.StopAccepting();

    {
        CallbackAdmission admission(drain);
        EXPECT_FALSE(static_cast<bool>(admission));
    }

    auto result = drain.WaitForDrain(std::chrono::milliseconds(50));
    EXPECT_TRUE(result.has_value());
}

} // namespace dds_gateway::ddsd::test
