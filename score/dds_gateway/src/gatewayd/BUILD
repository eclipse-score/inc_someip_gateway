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
    name = "gatewayd_core_lib",
    srcs = [
        "GatewayRuntime.cpp",
        "LocalServiceInstance.cpp",
        "LocalServiceManager.cpp",
        "RemoteServiceInstance.cpp",
        "RemoteServiceManager.cpp",
    ],
    visibility = ["//visibility:public"],
    deps = [
        "//score/dds_gateway/include/configparser:configparser_headers",
        "//score/dds_gateway/include/error:ddsgwerror_lib",
        "//score/dds_gateway/include/gatewayd:gatewayd_new_headers",
        "//score/dds_gateway/include/runtime:runtime_capacity_header",
        "//score/dds_gateway/include/network:SocomTransport_headers",
        "//score/dds_gateway/include/gatewayd/serialization:serialization_headers",
        "//score/dds_gateway/include/types:dds_types_lib",
        "//score/dds_gateway/include/types:type_registry_headers",
        "@score_baselibs//score/mw/log:log",
        "@score_baselibs//score/os:unistd",
        "@score_baselibs//score/result",
        "@score_communication//score/mw/com:com",
    ],
)
cc_library(
    name = "gatewayd_lib",
    srcs = [],
    visibility = ["//visibility:public"],
    deps = [
        ":gatewayd_core_lib",
        "//score/dds_gateway/include/network:GatewayTransport_headers",
        "//score/dds_gateway/include/network:SocomTransport_headers",
        "//score/dds_gateway/src/network:SocomTransport",
        "//score/dds_gateway/src/types:type_lib",
        "//score/dds_gateway/src/types:type_registry_lib",
        "//score/dds_gateway/src/configparser:configparser_lib",
        "@score_baselibs//score/json:json_parser",
        "@score_communication//score/mw/com:com",
        "//score/dds_gateway/src/serialization:serialization_lib",
        "//score/dds_gateway/include/error:ddsgwerror_lib",
        "@score_baselibs//score/result",
    ],
)
cc_binary(
    name = "gatewayd",
    srcs = ["main.cpp"],
    visibility = ["//visibility:public"],
    deps = [
        ":gatewayd_lib",
        "@score_baselibs//score/mw/log:log",
        "@score_baselibs//score/os:unistd",
        "@score_communication//score/mw/com:com",
    ],
)
