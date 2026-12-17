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
    name = "cyclonedds_adapter_lib",
    srcs = [
        "CycloneDdsDataReader.cpp",
        "CycloneDdsDispatcher.cpp",
        "CycloneDdsDataWriter.cpp",
        "CycloneDdsParticipant.cpp",
        "CycloneDdsPublisher.cpp",
        "CycloneDdsSubscriber.cpp",
        "CycloneDdsTopic.cpp",
        "CycloneDdsStackRegistrar.cpp",
        "CycloneDdsStack.cpp"
    ],
    hdrs = [
        "//score/dds_gateway/include/ddsd/dds/adapter/cyclonedds:cyclonedds_adapter_headers",
    ],
    deps = [
        "//score/dds_gateway/include/ddsd:callback_drain_header",
        "//score/dds_gateway/include/ddsd/dds:dds_interfaces",
        "//score/dds_gateway/include/ddsd/dds/factory:dds_factory_headers",
        "//score/dds_gateway/include/ddsd/dds/adapter/cyclonedds:cyclonedds_adapter_headers",
        "//score/dds_gateway/include/gatewayd/serialization:serializer_headers",
        "//score/dds_gateway/include/ddsd/dds:dds_types_lib",
        "//score/dds_gateway/include/error:ddsgwerror_lib",
        "@cyclonedds//:ddsc",

    ],
    visibility = ["//visibility:public"],
    alwayslink = True,
)
