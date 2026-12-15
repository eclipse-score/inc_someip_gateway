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

load("@rules_cc//cc:defs.bzl", "cc_library")

cc_library(
    name = "callback_drain_header",
    hdrs = [
        "CallbackDrain.h",
    ],
    visibility = ["//visibility:public"],
    deps = [
        "//score/dds_gateway/include/error:ddsgwerror_lib",
        "@score_baselibs//score/result",
    ],
)

cc_library(
    name = "Ddsd_headers",
    hdrs = [
        "DdsdTopology.h",
        "DdsPublishService.h",
        "DdsSubscribeService.h",
        "SocomSampleSink.h",
    ],
    visibility = ["//visibility:public"],
    deps = [
        ":callback_drain_header",
        "//score/dds_gateway/include/runtime:runtime_capacity_header",
        "//score/dds_gateway/include/configparser:configparser_headers",
        "//score/dds_gateway/include/network:GatewayTransport_headers",
        "//score/dds_gateway/include/types:dds_types_lib",
    ],
)

cc_library(
    name = "ddsd_runtime_headers",
    hdrs = [
        "DdsdRuntime.h",
    ],
    visibility = ["//visibility:public"],
    deps = [
        ":Ddsd_headers",
        "//score/dds_gateway/include/configparser:configparser_headers",
        "//score/dds_gateway/include/ddsd/admin:Admin_topic_headers",
        "//score/dds_gateway/include/network:SocomTransport_headers",
        "//score/dds_gateway/include/runtime:runtime_capacity_header",
    ],
)
