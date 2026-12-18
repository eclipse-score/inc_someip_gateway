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

# Bidirectional SOME/IP gateway event-exchange integration-test package.

load("@rules_cc//cc:defs.bzl", "cc_binary", "cc_library")
load("@rules_python//python:defs.bzl", "py_library")
load("@score_communication//bazel/tools:json_schema_validator.bzl", "validate_json_schema_test")
load("@rules_pkg//pkg:mappings.bzl", "pkg_attributes", "pkg_files")
load("@score_tooling//:defs.bzl", "score_py_pytest")
load("//bazel/tools:someip_config.bzl", "generate_someip_config_bin")
load("//quality/integration_testing:integration_testing.bzl", "integration_test")

exports_files([
    "config/app_mw_com_config.json",
    "config/gatewayd_mw_com_config.json",
    "config/vsomeip.json",
    "config/mw_someip_config.json",
])

cc_library(
    name = "service_interface",
    hdrs = [
        "payload_helpers.h",
        "service_interface.h",
    ],
    visibility = ["//visibility:private"],
    deps = [
        "@score_communication//score/mw/com",
        "//score/serializer:pre_serialized_data",
    ],
)

cc_binary(
    name = "event_exchange_app",
    srcs = ["event_exchange_app.cpp"],
    visibility = ["//tests/integration_test:__subpackages__"],
    deps = [
        ":service_interface",
        "@score_baselibs//score/mw/log",
        "@score_communication//score/mw/com",
    ],
)

# Generate the gatewayd flatbuffer binary from the single JSON source.
generate_someip_config_bin(
    name = "mw_someip_config_bin",
    json = "config/mw_someip_config.json",
    output = "mw_someip_config.bin",
    visibility = ["//tests/integration_test:__subpackages__"],
)

# Schema validation. Each per-process mw::com manifest is validated against the
# upstream schema; the mw_someip_config.json is validated by
# generate_someip_config_bin internally.
validate_json_schema_test(
    name = "app_mw_com_config_schema_valid",
    size = "small",
    json = "config/app_mw_com_config.json",
    schema = "@score_communication//score/mw/com:config_schema",
    tags = ["lint"],
)

validate_json_schema_test(
    name = "gatewayd_mw_com_config_schema_valid",
    size = "small",
    json = "config/gatewayd_mw_com_config.json",
    schema = "@score_communication//score/mw/com:config_schema",
    tags = ["lint"],
)

validate_json_schema_test(
    name = "vsomeip_config_schema_valid",
    size = "small",
    json = "config/vsomeip.json",
    schema = "//tests/tc8_conformance:config/tc8_vsomeip_config.schema.json",
    tags = ["lint"],
)

# Host-side SOME/IP + SD peer imported by test_event_exchange. Exposed as a
# py_library so the test can `from event_exchange.someip_peer import ...`.
py_library(
    name = "someip_peer",
    testonly = True,
    srcs = [
        "__init__.py",
        "someip_peer.py",
    ],
    imports = [".."],
    target_compatible_with = ["@platforms//os:linux"],
    visibility = ["//tests/integration_test:__subpackages__"],
    deps = ["//tests/tc8_conformance:tc8-helpers-lib"],
)

score_py_pytest(
    name = "test_someip_peer",
    size = "medium",
    srcs = ["test_someip_peer.py"],
    target_compatible_with = ["@platforms//os:linux"],
    deps = [":someip_peer"],
)

pkg_files(
    name = "event-exchange-pkg",
    testonly = True,
    srcs = [
        ":config/app_mw_com_config.json",
        ":config/gatewayd_mw_com_config.json",
        ":config/vsomeip.json",
        ":event_exchange_app",
        ":mw_someip_config_bin",
        "//score/gatewayd",
        "//score/serializer:null_serializer",
        "//score/someipd",
        "//score/someipd:etc/mw_com_config.json",
        "//tests/integration_test:vsomeip-runtime-pkg",
    ],
    attributes = pkg_attributes(
        mode = "0777",
    ),
    renames = {
        "//score/someipd:etc/mw_com_config.json": "someipd_mw_com_config.json",
    },
)

integration_test(
    name = "test_event_exchange",
    timeout = "moderate",
    srcs = [
        "//tests/integration_test:conftest.py",
        "//tests/integration_test:util.py",
        "test_event_exchange.py",
    ],
    filesystem = ":event-exchange-pkg",
    deps = [
        ":someip_peer",
        "//tests/common:capture",
        "@score_someip_gateway_pip//pytest",
        "@score_tooling//python_basics/score_pytest:attribute_plugin",
    ],
)
