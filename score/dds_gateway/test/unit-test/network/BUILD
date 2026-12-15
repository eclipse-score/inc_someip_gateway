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

load("@rules_cc//cc:defs.bzl", "cc_binary")

_TRANSPORT_TEST_DEPS = [
    "//score/dds_gateway/include/configparser:configparser_headers",
    "//score/dds_gateway/include/error:ddsgwerror_lib",
    "//score/dds_gateway/src/network:SocomTransport",
    "//score/dds_gateway/src/types:type_lib",
    "//score/dds_gateway/src/types:type_registry_lib",
    "@score_communication//score/mw/com:com",  # Config.h includes mw::com's DataTypeMetaInfo
    "//score/gateway_ipc_binding:gateway_ipc_binding_mw_com",  # the binding's limits, for boundary tests
]

# The peer daemon of the crash tests, as a separate program that a test can kill with SIGKILL.
cc_binary(
    name = "socom_transport_peer",
    testonly = True,
    srcs = [
        "SocomTransportPeer.cpp",
        "SocomTransportTestUtils.h",
    ],
    deps = _TRANSPORT_TEST_DEPS + ["@googletest//:gtest"],
)

# Unit tests of the SOCom transport (v2 interfaces).
cc_test(
    name = "socom_transport_test",
    srcs = [
        "SocomTransportAllocationTest.cpp",  # replaces operator new for the whole test program
        "SocomTransportCallbackTest.cpp",
        "SocomTransportCommunicationTest.cpp",
        "SocomTransportCrashTest.cpp",
        "SocomTransportInitializationTest.cpp",
        "SocomTransportLifecycleTest.cpp",
        "SocomTransportStressTest.cpp",
        "SocomTransportTestUtils.h",
    ],
    data = [":socom_transport_peer"],
    tags = ["manual"],
    deps = _TRANSPORT_TEST_DEPS + ["@googletest//:gtest_main"],
)
