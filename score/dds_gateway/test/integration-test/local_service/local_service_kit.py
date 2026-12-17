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
"""Shared parts of the local-service integration tests: processes, their log lines, and a base
test case that starts and stops them.

mw::log writes its own space around every value ("prepared  1  services"), so lines are compared
with all white space removed (see Process.count() and Process.matches()).
"""

import argparse
import itertools
import json
import os
import re
import shutil
import signal
import struct
import subprocess
import sys
import tempfile
import threading
import time
import unittest

ARGS = None  # the command-line arguments, set in main()

TIMEOUT_S = 10.0  # LoLa service discovery and the transport start take well below 1 s

_CHANNEL_NUMBERS = itertools.count()

# LoLa's offer markers of the test services (service/instance ids of mw_com_config.json). A
# provider that was killed leaves its marker behind, and gatewayd would then discover a dead
# provider.
_LOLA_OFFER_PATHS = [
    "/tmp/mw_com_lola/service_discovery/100/1",  # app_a/DoorStatus
    "/tmp/mw_com_lola/service_discovery/200/1",  # probe/Probe1
    "/tmp/mw_com_lola/service_discovery/200/2",  # probe/Probe2
]


def squash(text):
    """The text without any white space."""
    return "".join(text.split())


# --- the data types of the test applications, and their bytes ------------------------
#
# The C++ layouts (x86-64): (member, offset, struct format). They must match the C++ structs:
# DoorStatus in examples/scenarios/single_service/single_event/interface.h and probe_interface.h,
# AlignmentProbe in probe_interface.h (whose static_assert checks the size). The test computes the
# bytes from these layouts itself, independently of gatewayd's type compiler and serializer.

DOOR_STATUS = {"size": 2, "members": [("door_id", 0, "B"), ("is_open", 1, "?")]}
ALIGNMENT_PROBE = {"size": 32, "members": [
    ("u8_first", 0, "B"),   # then 3 padding bytes
    ("u32", 4, "I"),
    ("u8_second", 8, "B"),  # then 1 padding byte
    ("u16", 10, "H"),       # then 4 padding bytes
    ("u64", 16, "Q"),
    ("flag", 24, "?"),      # then 7 padding bytes
]}

_PUBLISHED = r"Published(\w+)\{(.*?)\}"


def published_values(process, type_name):
    """Every value the application printed for `type_name` ("Published DoorStatus{door_id=16,
    is_open=true}"), as {member: number}."""
    values = []
    for match in process.matches(_PUBLISHED):
        if match.group(1) != type_name:
            continue
        value = {}
        for pair in match.group(2).split(","):
            name, text = pair.split("=")
            value[name] = {"true": 1, "false": 0}.get(text, None)
            if value[name] is None:
                value[name] = int(text)
        values.append(value)
    return values


def native_bytes(layout, value):
    """The member bytes of `value` at their C++ offsets: {offset: bytes} (padding is not set)."""
    return {offset: struct.pack("<" + fmt, value[name]) for name, offset, fmt in layout["members"]}


def xcdr1_bytes(layout, value):
    """The XCDR1 serialization of `value` (little-endian): the 4-byte encapsulation header
    00 01 00 00, then every member aligned to its own size, counted from the start of the body,
    then zero padding up to a multiple of 4 (as CycloneDDS writes it)."""
    body = bytearray()
    for name, _, fmt in layout["members"]:
        size = struct.calcsize("<" + fmt)
        body += bytes((-len(body)) % size)
        body += struct.pack("<" + fmt, value[name])
    body += bytes((-len(body)) % 4)
    return bytes([0x00, 0x01, 0x00, 0x00]) + bytes(body)


class Process:
    """One started program; a background thread collects its output lines."""

    def __init__(self, name, argv, env):
        self.name = name
        self._lines = []
        self._lock = threading.Lock()
        # stdbuf: line-buffered stdout, so no line is lost when the program is killed.
        prefix = ["stdbuf", "-oL", "-eL"] if shutil.which("stdbuf") else []
        self.proc = subprocess.Popen(
            prefix + argv,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            env=env,
            text=True,
            errors="replace",
        )
        self._reader = threading.Thread(target=self._read, daemon=True)
        self._reader.start()

    def _read(self):
        for line in self.proc.stdout:
            with self._lock:
                self._lines.append(line.rstrip("\n"))
        self.proc.stdout.close()

    def lines(self):
        with self._lock:
            return list(self._lines)

    def count(self, text):
        """How many output lines contain `text` (white space ignored)."""
        needle = squash(text)
        return sum(1 for line in self.lines() if needle in squash(line))

    def first_index(self, text):
        """The index of the first output line that contains `text`, or None."""
        needle = squash(text)
        for index, line in enumerate(self.lines()):
            if needle in squash(line):
                return index
        return None

    def matches(self, pattern):
        """The match objects of `pattern` (a regular expression without white space) in every
        output line, in output order; each line is searched with its white space removed."""
        regex = re.compile(pattern)
        found = []
        for line in self.lines():
            match = regex.search(squash(line))
            if match is not None:
                found.append(match)
        return found

    def wait_until(self, condition, timeout=TIMEOUT_S):
        """Waits until `condition()` is true; False after the timeout or once the program ended
        without it."""
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            if condition():
                return True
            if self.proc.poll() is not None:
                self._reader.join(timeout=1.0)  # the last lines may still be in the pipe
                return condition()
            time.sleep(0.05)
        return False

    def wait_for(self, text, count=1, timeout=TIMEOUT_S):
        """Waits until `count` lines contain `text`; False after the timeout."""
        return self.wait_until(lambda: self.count(text) >= count, timeout)

    def running(self):
        return self.proc.poll() is None

    def wait_exit(self, timeout=TIMEOUT_S):
        """The exit code, or None if the program still runs after the timeout."""
        try:
            self.proc.wait(timeout=timeout)
        except subprocess.TimeoutExpired:
            return None
        self._reader.join(timeout=1.0)
        return self.proc.returncode

    def stop(self, sig=signal.SIGTERM, timeout=TIMEOUT_S):
        """Sends `sig` and waits; the exit code, or None if it had to be killed."""
        if self.running():
            self.proc.send_signal(sig)
            try:
                self.proc.wait(timeout=timeout)
            except subprocess.TimeoutExpired:
                self.proc.kill()
                self.proc.wait()
                self._reader.join(timeout=1.0)
                return None
        self._reader.join(timeout=1.0)
        return self.proc.returncode

    def output(self):
        return "\n".join(self.lines())


class LocalServiceTestCase(unittest.TestCase):
    """Starts gatewayd and mw::com applications for one test, and stops them afterwards."""

    # The mw::log configuration of every started process; a subclass may choose another one.
    def logging_config(self):
        return ARGS.logging_config

    def setUp(self):
        self.tmp = tempfile.mkdtemp(dir=os.environ.get("TEST_TMPDIR"))
        # Own channel per test: the transport's socket and shared-memory names derive from it.
        self.channel = "lsit_{}_{}".format(os.getpid(), next(_CHANNEL_NUMBERS))
        self.mwcom_config_path = self.write_mwcom_config()
        self.env = dict(
            os.environ,
            MW_LOG_CONFIG_FILE=self.logging_config(),
            SCORE_MW_COM_CONFIG=self.mwcom_config_path,
        )
        self.processes = []

    def write_mwcom_config(self):
        with open(ARGS.mwcom_config) as source:
            config = json.load(source)
        has_someipd_type = any(
            st.get("serviceTypeName") == "/score/someip/SomeipdService"
            for st in config.get("serviceTypes", [])
        )
        if not has_someipd_type:
            config.setdefault("serviceTypes", []).append({
                "serviceTypeName": "/score/someip/SomeipdService",
                "version": {"major": 1, "minor": 0},
                "bindings": [{
                    "binding": "SHM",
                    "serviceId": 6400,
                    "methods": [{"methodName": "AddServiceConfiguration", "methodId": 1}]
                }]
            })
        config.setdefault("serviceInstances", []).append({
            "instanceSpecifier": self.channel,
            "serviceTypeName": "/score/someip/SomeipdService",
            "version": {"major": 1, "minor": 0},
            "instances": [{
                "instanceId": 1,
                "asil-level": "QM",
                "binding": "SHM",
                "methods": [{"methodName": "AddServiceConfiguration", "queueSize": 1}]
            }]
        })
        path = os.path.join(self.tmp, "mw_com_config.json")
        with open(path, "w") as target:
            json.dump(config, target)
        return path

    def tearDown(self):
        # SIGTERM first: a killed application leaves its LoLa offer behind in /tmp/mw_com_lola,
        # and the next test's gatewayd would "discover" that dead provider.
        for process in reversed(self.processes):
            if process.stop(signal.SIGTERM, timeout=5.0) is None:
                print("{} did not stop on SIGTERM and was killed".format(process.name))
        for process in self.processes:  # shown in the test log, also when a test passes
            print("----- {} (exit code {}) -----\n{}".format(
                process.name, process.proc.returncode, process.output()))
        shutil.rmtree(self.tmp, ignore_errors=True)

    def write_config(self, template=None, change=None):
        """The gateway config `template` with this test's channel; `change(config)` may edit it."""
        with open(template or ARGS.gateway_config) as source:
            config = json.load(source)
        config["ipc"]["channel_name"] = self.channel
        if change is not None:
            change(config)
        path = os.path.join(self.tmp, "gateway_config.json")
        with open(path, "w") as target:
            json.dump(config, target)
        return path

    def start(self, name, argv):
        process = Process(name, argv, self.env)
        self.processes.append(process)
        return process

    def start_gatewayd(self, config_path=None):
        config_path = config_path or self.write_config()
        return self.start("gatewayd", [ARGS.gatewayd, config_path, self.mwcom_config_path])

    def start_started_gatewayd(self, config_path=None):
        gatewayd = self.start_gatewayd(config_path)
        self.assertTrue(gatewayd.wait_for("GatewayRuntime successfully started"), "gatewayd did not start")
        return gatewayd

    def start_app_a(self):
        """app_a, once it offers app_a/DoorStatus (its SIGTERM handler is installed by then)."""
        app_a = self.start("app_a", [ARGS.app_a, self.mwcom_config_path])
        self.assertTrue(app_a.wait_for("[app_a] Offering app_a/DoorStatus"), "app_a did not offer its service")
        return app_a

    def start_fake_ddsd(self, config_path, name="fake_ddsd"):
        """The fake ddsd with this gateway configuration (the same file as gatewayd's), once started."""
        fake = self.start(name, [ARGS.fake_ddsd, config_path, self.mwcom_config_path])
        self.assertTrue(fake.wait_for("[fake_ddsd] started on channel"), "the fake ddsd did not start")
        return fake

    def start_probe(self, instance_specifier):
        """A probe application that offers `instance_specifier`, once it offers it."""
        probe = self.start(instance_specifier, [ARGS.probe_app, self.mwcom_config_path, instance_specifier])
        self.assertTrue(probe.wait_for("[probe] Offering " + instance_specifier),
                        "{} was not offered".format(instance_specifier))
        return probe


def main():
    global ARGS
    parser = argparse.ArgumentParser()
    for option in ("--gatewayd", "--app-a", "--gateway-config", "--mwcom-config", "--logging-config"):
        parser.add_argument(option, required=True)
    for option in ("--probe-app", "--probe-gateway-config", "--debug-logging-config", "--fake-ddsd"):
        parser.add_argument(option)
    ARGS, unittest_args = parser.parse_known_args()
    for name, value in vars(ARGS).items():  # Bazel passes runfiles paths: make them absolute
        if value is not None:
            setattr(ARGS, name, os.path.abspath(value))
    unittest.main(module="__main__", argv=[sys.argv[0]] + unittest_args, verbosity=2)
