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
// Slice 5 (v2 interfaces): a peer daemon that CRASHES. The other tests stop a daemon gracefully
// (its destructor withdraws every service first). Here the peer runs as a separate program
// (SocomTransportPeer.cpp) and is killed with SIGKILL: only its socket closes, and the surviving
// daemon must notice by itself. A new peer on the same channel must then link up again: no
// stale socket name or shared-memory region may block it.

#include "score/dds_gateway/test/unit-test/network/SocomTransportTestUtils.h"

#include <gtest/gtest.h>

#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cstdlib>
#include <string>
#include <vector>

extern char** environ;

namespace dds_gateway::network::test
{
namespace
{

/// Path of the peer program in the test's runfiles.
std::string PeerProgramPath()
{
    const char* const runfiles = std::getenv("TEST_SRCDIR");
    const std::string relative{"dds_gateway/test/unit-test/network/socom_transport_peer"};
    return (runfiles != nullptr) ? (std::string{runfiles} + "/_main/" + relative) : relative;
}

/// The peer program, started as `role` on `channel_name`; killed with SIGKILL at the latest when
/// this object is destroyed, so a failing test leaves nothing running.
class PeerProcess final
{
public:
    PeerProcess(const std::string& channel_name, const std::string& role)
    {
        std::vector<std::string> arguments{PeerProgramPath(), channel_name, role};
        std::vector<char*> argv;
        for (auto& argument : arguments)
        {
            argv.push_back(argument.data());
        }
        argv.push_back(nullptr);
        if (posix_spawn(&pid_, arguments[0].c_str(), nullptr, nullptr, argv.data(), environ) != 0)
        {
            pid_ = -1;
        }
    }

    ~PeerProcess()
    {
        Kill();
    }

    PeerProcess(const PeerProcess&) = delete;
    PeerProcess& operator=(const PeerProcess&) = delete;

    bool Started() const noexcept
    {
        return pid_ > 0;
    }

    /// SIGKILL: the process ends at once, without running any destructor.
    void Kill() noexcept
    {
        if (pid_ > 0)
        {
            (void)kill(pid_, SIGKILL);
            (void)waitpid(pid_, nullptr, 0);
            pid_ = -1;
        }
    }

private:
    pid_t pid_{-1};
};

TEST(SocomTransportCrash, AKilledDdsdIsSeenByGatewaydAndARestartedDdsdLinksAgain)
{
    const auto config = MakeTestConfig();
    HandlerCounts counts;
    const auto gatewayd = PreparedOrFail(TransportRole::kGatewayd, config);
    ASSERT_NE(gatewayd, nullptr);
    RegisterCountingHandlers(*gatewayd, counts);
    ASSERT_TRUE(gatewayd->Start().has_value());

    PeerProcess ddsd{config.channel_name, "ddsd"};
    ASSERT_TRUE(ddsd.Started());
    ASSERT_TRUE(WaitUntil([&]() { return counts.CountOf(kCameraKey, true) == 1; }, kLinkTimeout));
    ASSERT_TRUE(WaitUntil([&]() { return counts.data.load() > 0; }, kLinkTimeout));

    ddsd.Kill();

    EXPECT_TRUE(WaitUntil([&]() { return counts.link_down.load() == 1; }, kLinkTimeout));
    EXPECT_TRUE(WaitUntil([&]() { return counts.CountOf(kCameraKey, false) == 1; }, kLinkTimeout));
    EXPECT_FALSE(gatewayd->IsReady());

    PeerProcess restarted{config.channel_name, "ddsd"};
    ASSERT_TRUE(restarted.Started());
    EXPECT_TRUE(WaitUntil([&]() { return counts.link_up.load() == 2; }, kLinkTimeout));
    EXPECT_TRUE(WaitUntil([&]() { return counts.CountOf(kCameraKey, true) == 2; }, kLinkTimeout));
    const int data_before = counts.data.load();
    EXPECT_TRUE(WaitUntil([&]() { return counts.data.load() > data_before; }, kLinkTimeout));  // fresh data
}

TEST(SocomTransportCrash, AKilledGatewaydIsSeenByDdsdAndARestartedGatewaydLinksAgain)
{
    const auto config = MakeTestConfig();
    HandlerCounts counts;
    const auto ddsd = PreparedOrFail(TransportRole::kDdsd, config);
    ASSERT_NE(ddsd, nullptr);
    RegisterCountingHandlers(*ddsd, counts);
    ASSERT_TRUE(ddsd->Start().has_value());

    PeerProcess gatewayd{config.channel_name, "gatewayd"};
    ASSERT_TRUE(gatewayd.Started());
    ASSERT_TRUE(WaitUntil([&]() { return counts.CountOf(kFrontDoorKey, true) == 1; }, kLinkTimeout));
    ASSERT_TRUE(WaitUntil([&]() { return counts.data.load() > 0; }, kLinkTimeout));

    gatewayd.Kill();

    EXPECT_TRUE(WaitUntil([&]() { return counts.link_down.load() == 1; }, kLinkTimeout));
    EXPECT_TRUE(WaitUntil([&]() { return counts.CountOf(kFrontDoorKey, false) == 1; }, kLinkTimeout));
    EXPECT_FALSE(ddsd->IsReady());

    PeerProcess restarted{config.channel_name, "gatewayd"};
    ASSERT_TRUE(restarted.Started());
    EXPECT_TRUE(WaitUntil([&]() { return counts.link_up.load() == 2; }, kLinkTimeout));
    EXPECT_TRUE(WaitUntil([&]() { return counts.CountOf(kFrontDoorKey, true) == 2; }, kLinkTimeout));
    const int data_before = counts.data.load();
    EXPECT_TRUE(WaitUntil([&]() { return counts.data.load() > data_before; }, kLinkTimeout));  // fresh data
}

}  // namespace
}  // namespace dds_gateway::network::test
