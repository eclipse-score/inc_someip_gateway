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
    name = "gatewayd_test",
    srcs = [
        "ConfigParserTest.cpp",
        "DynamicSerializerTest.cpp",
        "GatewayRuntimeTest.cpp",
        "LocalServiceInstanceTest.cpp",
        "LocalServiceManagerTest.cpp",
        "TransportConfigTest.cpp",
        "TypeCompilerTest.cpp",
    ],
    deps = [
        "//score/dds_gateway/src/gatewayd:gatewayd_lib",
        "//score/dds_gateway/include/gatewayd:gatewayd_new_headers",
        "//score/dds_gateway/include/network:GatewayTransport_headers",
        "//score/dds_gateway/include/types:type_registry_headers",
        "//score/dds_gateway/src/types:type_registry_lib",
        "//score/dds_gateway/src/configparser:configparser_lib",
        "//score/dds_gateway/include/configparser:configparser_headers",
        "@score_baselibs//score/json:json_parser",
        "@googletest//:gtest_main",
    ],
)
