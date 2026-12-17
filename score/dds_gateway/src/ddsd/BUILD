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

cc_library(
    name = "ddsd_runtime_lib",
    srcs = [
        "DdsdRuntime.cpp",
    ],
    visibility = ["//visibility:public"],
    deps = [
        ":ddsd_lib",
        "//score/dds_gateway/include/ddsd:ddsd_runtime_headers",
        "//score/dds_gateway/include/error:ddsgwerror_lib",
        "//score/dds_gateway/src/ddsd/admin:Admin_topic_lib",
        "@score_baselibs//score/result",
    ],
)

cc_library(
    name = "ddsd_lib",
    srcs = [
        "DdsdTopology.cpp",
        "DdsPublishService.cpp",
        "DdsSubscribeService.cpp",
    ],
    visibility = ["//visibility:public"],
    deps = [
        "//score/dds_gateway/include/configparser:configparser_headers",
        "//score/dds_gateway/include/ddsd:Ddsd_headers",
        "//score/dds_gateway/include/network:GatewayTransport_headers",
        "//score/dds_gateway/include/network:SocomTransport_headers",
        "//score/dds_gateway/src/network:SocomTransport",
        "//score/dds_gateway/include/ddsd/dds:dds_interfaces",

        "//score/dds_gateway/src/configparser:configparser_lib",
        "//score/dds_gateway/src/types:type_lib",
        "//score/dds_gateway/src/types:type_registry_lib",
        "//score/dds_gateway/include/error:ddsgwerror_lib",

        "@score_baselibs//score/json:json_parser",
        "@score_communication//score/mw/com:com",
        "@score_baselibs//score/result",
    ],
)

cc_binary(
    name = "ddsd",
    srcs = ["main.cpp"],
    visibility = ["//visibility:public"],
    deps = [
        ":ddsd_lib",
        ":ddsd_runtime_lib",
        "//score/dds_gateway/src:dds_core",
        "//score/dds_gateway/src/ddsd/adapter/cyclonedds:cyclonedds_adapter_lib",
        "//score/dds_gateway/src/ddsd/admin:Admin_topic_lib",
        "@score_communication//score/mw/com:com",
        "@cyclonedds//:ddsc",
    ],
)
