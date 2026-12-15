# *******************************************************************************
# Copyright (c) 2026 Contributors to the Eclipse Foundation
#
# See the NOTICE file(s) distributed with this work for additional
# information regarding copyright ownership.
#
# This program and the accompanying materials are made available under the
# terms of the Apache License Version 2.0 which is available at
# https://www.apache.org/licenses/LICENSE-2.0
#
# SPDX-License-Identifier: Apache-2.0
# *******************************************************************************

load("@rules_cc//cc:defs.bzl", "cc_binary", "cc_library")

# app_a/BUILD.bazel
#
# Reuses the same external dep labels that resolved successfully in
# dds_gateway/src/gatewayd/BUILD.bazel for score::mw::com/score::mw::log/
# score::Result -- if those differ in your workspace, copy whatever your
# working gatewayd BUILD.bazel uses for these three, since App A needs
# nothing beyond them.


cc_library(
    name = "simple_message_lib",
    srcs = [],
    hdrs = ["interface.h"],
    visibility = ["//visibility:private"],
)

cc_binary(
    name = "mwcom_publisher",
    srcs = ["mwcom_publisher.cpp"],
    visibility = ["//visibility:public"],
    deps = [
        ":simple_message_lib",
        "@score_communication//score/mw/com:com",
        "@score_baselibs//score/result",
    ],
)


cc_binary(
    name = "mwcom_subscriber",
    srcs = ["mwcom_subscriber.cpp"],
    visibility = ["//visibility:public"],
    deps = [
        ":simple_message_lib",
        "@score_communication//score/mw/com:com",
        "@score_baselibs//score/result",
    ],
)

cc_binary(
    name = "door_publisher",
    srcs = ["door_publisher.cpp"],
    visibility = ["//visibility:public"],
    deps = [
        ":simple_message_lib",
        "@score_communication//score/mw/com:com",
        "@score_baselibs//score/result",
    ],
)

cc_binary(
    name = "window_publisher",
    srcs = ["window_publisher.cpp"],
    visibility = ["//visibility:public"],
    deps = [
        ":simple_message_lib",
        "@score_communication//score/mw/com:com",
        "@score_baselibs//score/result",
    ],
)

cc_binary(
    name = "door_subscriber",
    srcs = ["door_subscriber.cpp"],
    visibility = ["//visibility:public"],
    deps = [
        ":simple_message_lib",
        "@score_communication//score/mw/com:com",
        "@score_baselibs//score/result",
    ],
)

cc_binary(
    name = "window_subscriber",
    srcs = ["window_subscriber.cpp"],
    visibility = ["//visibility:public"],
    deps = [
        ":simple_message_lib",
        "@score_communication//score/mw/com:com",
        "@score_baselibs//score/result",
    ],
)

cc_binary(
    name = "dds_subscriber",
    srcs = ["dds_subscriber.cpp"],
    visibility = ["//visibility:public"],
    deps = [
        "@cyclonedds//:ddsc",  # placeholder -- confirm against your adapter's real deps
    ],
)

cc_binary(
    name = "dds_publisher",
    srcs = ["dds_publisher.cpp"],
    visibility = ["//visibility:public"],
    deps = [
        "@cyclonedds//:ddsc",  # placeholder -- confirm against your adapter's real deps
    ],
)
