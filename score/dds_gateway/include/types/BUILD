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
    name = "dds_types_lib",
    hdrs = [
        "CdrByteOrder.h",
        "DynamicType.h",
        "IDataType.h",
        "GatewayTypes.h",
        "TypeHelpers.h",
    ],
    visibility = ["//visibility:public"],
)
cc_library(
    name = "type_registry_header",
    hdrs = [
        "TypeRegistry.h",
    ],
    visibility = ["//visibility:public"],
    deps = [
        ":dds_types_lib",
        "@score_baselibs//score/result",
    ],
)
cc_library(
    name = "type_registry_headers",
    hdrs = [
        "TypeRegistry.h",
        "TypeCompiler.h",
        "TypeRegistryBuilder.h",
    ],
    visibility = ["//visibility:public"],
    deps = [
        ":dds_types_lib",
        "//score/dds_gateway/src/configparser:configparser_lib",
    ]
)
