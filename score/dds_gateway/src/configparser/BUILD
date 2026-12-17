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
    name = "configparser_lib",
    srcs = ["ConfigParser.cpp"],
    visibility = ["//visibility:public"],
    deps = [
        "@score_baselibs//score/json",
        "@score_baselibs//score/result",
        "//score/dds_gateway/include/ddsd/dds:dds_interfaces",
        "//score/dds_gateway/include/types:dds_types_lib",
        "//score/dds_gateway/include/configparser:configparser_headers",
        "//score/dds_gateway/include/error:ddsgwerror_lib",
    ],
)
