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
    name = "Admin_topic_lib",
    srcs = [
        "AdminTopicBuilder.cpp",
        "AdminTopicCodec.cpp",
        "AdminTopicPublisher.cpp",
        "AdminTopicSubscriber.cpp",
        "DdsServiceAvailabilityRegistry.cpp"
    ],
    hdrs = [
        "//score/dds_gateway/include/ddsd/dds/factory:dds_factory_headers",
    ],
    deps = [
        "//score/dds_gateway/include/ddsd/admin:Admin_topic_headers",
        "//score/dds_gateway/src/configparser:configparser_lib",
        "//score/dds_gateway/src/types:type_lib",
        "//score/dds_gateway/src/types:type_registry_lib",
        "//score/dds_gateway/include/error:ddsgwerror_lib",
    ],
    visibility = ["//visibility:public"],
)
