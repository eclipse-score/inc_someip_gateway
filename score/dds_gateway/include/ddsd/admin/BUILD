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
    name = "Admin_topic_headers",

    hdrs = [
        "AdminTopicBuilder.h",
        "AdminTopicTypes.h",
        "AdminTopicCodec.h",
        "AdminTopicPublisher.h",
        "AdminTopicSchema.h",
        "AdminTopicSubscriber.h",
        "DdsServiceAvailabilityRegistry.h"
    ],


    deps = [
        "//score/dds_gateway/include/ddsd/dds:dds_interfaces",
        "//score/dds_gateway/include/ddsd:Ddsd_headers",
    ],

    visibility = ["//visibility:public"],
)
