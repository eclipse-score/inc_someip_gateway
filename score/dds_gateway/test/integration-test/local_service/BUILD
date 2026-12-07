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
# Tags:
#  * "local": several cooperating processes that use /dev/shm (LoLa and the transport's
#    shared memory) and abstract unix sockets: they must run outside the sandbox.
#  * "exclusive": LoLa's shared-memory names of the test services are global on the
#    machine, so no other test may run at the same time.

load("@rules_cc//cc:defs.bzl", "cc_binary")
load("@rules_python//python:defs.bzl", "py_library", "py_test")

_GATEWAYD = "//score/dds_gateway/src/gatewayd:gatewayd"

_APP_A = "//score/dds_gateway/examples/scenarios/single_service/single_event:mwcom_publisher"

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

# The fake ddsd: the real SocomTransport in the ddsd role, without DDS; it prints the link, the
# availability of gatewayd's services and every CDR sample it receives.
cc_binary(
    name = "fake_ddsd",
    testonly = True,
    srcs = ["fake_ddsd.cpp"],
    deps = [
        "//score/dds_gateway/src/gatewayd:gatewayd_lib",
        "@score_baselibs//score/json:json_parser",
        "@score_baselibs//score/mw/log:log",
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
    tags = [
        "exclusive",
        "local",
    ],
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
    tags = [
        "exclusive",
        "local",
    ],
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
    tags = [
        "exclusive",
        "local",
    ],
    deps = [":local_service_kit"],
)

py_test(
    name = "fake_ddsd_test",
    srcs = ["test_fake_ddsd.py"],
    args = _COMMON_ARGS + [
        "--probe-app=$(rootpath %s)" % _PROBE,
        "--probe-gateway-config=$(rootpath configs/gateway_config_probe.json)",
        "--debug-logging-config=$(rootpath configs/logging_debug.json)",
        "--fake-ddsd=$(rootpath :fake_ddsd)",
    ],
    data = _COMMON_DATA + [
        "configs/gateway_config_probe.json",
        "configs/logging_debug.json",
        ":fake_ddsd",
        _PROBE,
    ],
    main = "test_fake_ddsd.py",
    tags = [
        "exclusive",
        "local",
    ],
    deps = [":local_service_kit"],
)
