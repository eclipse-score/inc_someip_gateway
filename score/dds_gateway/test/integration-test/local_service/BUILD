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
#
# Integration tests of gatewayd's local-service path: the real gatewayd and real mw::com
# applications run as separate processes; ddsd is absent, or replaced by the fake ddsd.
#
#   bazel test //score/dds_gateway/test/integration-test/local_service:all --test_output=all
#
#  * local_service_test:     configuration parsing, the transport's start without its
#                            peer, local service discovery, and the clean shutdown.
#  * discovery_threads_test: which thread runs the discovery callback (sync: inside
#                            StartFindService() on the main thread; async: on LoLa's
#                            thread), for several services, instances and events.
#  * sample_logs_test:       what gatewayd receives from mw::com, byte by byte (no ddsd).
#  * fake_ddsd_test:         with a fake ddsd (the real transport in the ddsd role, no DDS):
#                            the link, the offers, and the serialized XCDR1 bytes.
#
# Isolation: each test runs in Bazel's sandbox. The sandbox gives the test a private /dev/shm
# and /tmp (.bazelrc: --sandbox_tmpfs_path) for LoLa's and the transport's shared memory, and
# the tag "block-network" gives it a private network namespace, which also makes the abstract
# Unix sockets private. So the tests can run in parallel, like the tests of
# score/gateway_ipc_binding.

load("@rules_cc//cc:defs.bzl", "cc_binary")
load("@rules_python//python:defs.bzl", "py_library", "py_test")

_GATEWAYD = "//score/dds_gateway/src/gatewayd:gatewayd"

_APP_A = "//score/dds_gateway/examples/sample_apps:mwcom_publisher"


_PROBE = ":probe_publisher"

_COMMON_ARGS = [
    "--gatewayd=$(rootpath %s)" % _GATEWAYD,
    "--app-a=$(rootpath %s)" % _APP_A,
    "--gateway-config=$(rootpath configs/gateway_config.json)",
    "--mwcom-config=$(rootpath configs/mw_com_config.json)",
    "--logging-config=$(rootpath configs/logging.json)",
]

_COMMON_DATA = [
    "configs/gateway_config.json",
    "configs/logging.json",
    "configs/mw_com_config.json",
    _APP_A,
    _GATEWAYD,
]

# The test application: one instance of the probe service (DoorEvent + ProbeEvent with
# members of 1, 2, 4 and 8 bytes), chosen by its instance specifier.
cc_binary(
    name = "probe_publisher",
    testonly = True,
    srcs = [
        "probe_interface.h",
        "probe_publisher.cpp",
    ],
    deps = [
        "@score_baselibs//score/mw/log:log",
        "@score_communication//score/mw/com:com",
    ],
)

py_library(
    name = "local_service_kit",
    testonly = True,
    srcs = ["local_service_kit.py"],
    imports = ["."],
)

py_test(
    name = "local_service_test",
    srcs = ["test_local_service.py"],
    args = _COMMON_ARGS,
    data = _COMMON_DATA,
    main = "test_local_service.py",
    tags = ["block-network"],
    target_compatible_with = ["@platforms//os:linux"],
    deps = [":local_service_kit"],
)

py_test(
    name = "discovery_threads_test",
    srcs = ["test_discovery_threads.py"],
    args = _COMMON_ARGS + [
        "--probe-app=$(rootpath %s)" % _PROBE,
        "--probe-gateway-config=$(rootpath configs/gateway_config_probe.json)",
        "--debug-logging-config=$(rootpath configs/logging_debug.json)",
    ],
    data = _COMMON_DATA + [
        "configs/gateway_config_probe.json",
        "configs/logging_debug.json",
        _PROBE,
    ],
    main = "test_discovery_threads.py",
    tags = ["block-network"],
    target_compatible_with = ["@platforms//os:linux"],
    deps = [":local_service_kit"],
)

py_test(
    name = "sample_logs_test",
    srcs = ["test_sample_logs.py"],
    args = _COMMON_ARGS + [
        "--probe-app=$(rootpath %s)" % _PROBE,
        "--probe-gateway-config=$(rootpath configs/gateway_config_probe.json)",
        "--debug-logging-config=$(rootpath configs/logging_debug.json)",
    ],
    data = _COMMON_DATA + [
        "configs/gateway_config_probe.json",
        "configs/logging_debug.json",
        _PROBE,
    ],
    main = "test_sample_logs.py",
    tags = ["block-network"],
    target_compatible_with = ["@platforms//os:linux"],
    deps = [":local_service_kit"],
)
