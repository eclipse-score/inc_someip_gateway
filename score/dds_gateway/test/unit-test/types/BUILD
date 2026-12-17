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

cc_test(
    name = "native_abi_test",
    srcs = ["NativeAbiTest.cpp"],
    deps = [
        "//score/dds_gateway/src/types:type_lib",
        "//score/dds_gateway/src/types:type_registry_lib",
        "//score/dds_gateway/src/serialization:serialization_lib",
        "//score/dds_gateway/include/types:dds_types_lib",
        "//score/dds_gateway/include/types:type_registry_headers",
        "//score/dds_gateway/include/gatewayd/serialization:serialization_headers",
        "@score_baselibs//score/json:json_parser",
        "@score_communication//score/mw/com:com",
        "@googletest//:gtest_main",
    ],
)
