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
    name = "GatewayTransport_headers",
    hdrs = [
        "GatewayTransport.h",
        "IAvailabilitySender.h",
        "ISocomControl.h",
        "TransportConfig.h",
        "TransportReceiver.h",
        "TransportSender.h",
        "TransportSample.h",
    ],
    visibility = ["//visibility:public"],
    deps = [
        "//score/dds_gateway/include/runtime:runtime_capacity_header",
        "//score/dds_gateway/include/types:dds_types_lib",
        "//score/dds_gateway/include/types:type_registry_header",
        "@score_baselibs//score/result",
        "//score/socom",
    ],
)
cc_library(
    name = "SocomTransport_headers",
    hdrs = [
        "SocomTransport.h",
        "SocomTransportDefinitions.h",
    ],
    visibility = ["//visibility:public"],
    deps = [
        ":GatewayTransport_headers",
        "//score/gateway_ipc_binding:gateway_ipc_binding_mw_com",
        "//score/socom",
    ],
)
