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
"""What gatewayd receives from mw::com, checked byte by byte (no ddsd).

gatewayd logs at Debug level, for every sample that mw::com delivers:
  "[gatewayd] From mw::com: service_id=<s>, instance_id=<i>, event_id=<e>, bytes=<n>: <hex bytes>"
  "[gatewayd]   decoded: service_id=<s>, instance_id=<i>, event_id=<e>: <member>=<value> ..."
and, only for a sample that it forwards to ddsd (never without ddsd):
  "[gatewayd] CDR to ddsd: service_id=<s>, instance_id=<i>, event_id=<e>, bytes=<n>: <hex bytes>"

The applications print every value they publish ("Published DoorStatus{door_id=16, is_open=true}").
The test computes the native bytes of each published value ITSELF, from the C++ layouts below
(Python's struct module), independently of gatewayd's type compiler, and compares them with
gatewayd's dump. A wrong offset or padding in the type compiler would show as different bytes.
"""

import re

import local_service_kit as kit

DOOR_STATUS = kit.DOOR_STATUS
ALIGNMENT_PROBE = kit.ALIGNMENT_PROBE
published_values = kit.published_values
native_bytes = kit.native_bytes

_FROM_MWCOM = (r"\[gatewayd\]Frommw::com:service_id=(\d+),instance_id=(\d+),event_id=(\d+),"
               r"bytes=(\d+):([0-9a-f]*)")
_DECODED = r"\[gatewayd\]decoded:service_id=(\d+),instance_id=(\d+),event_id=(\d+):(.*)"


class SamplesFromMwcom(kit.LocalServiceTestCase):
    """gatewayd's view of the samples it receives, against what the applications published."""

    def logging_config(self):
        return kit.ARGS.debug_logging_config

    # --- helpers ---------------------------------------------------------------------

    def received(self, gatewayd, service_id, instance_id, event_id):
        """(size, bytes) of every "From mw::com" dump of this event, in output order."""
        return [(int(m.group(4)), bytes.fromhex(m.group(5))) for m in gatewayd.matches(_FROM_MWCOM)
                if (int(m.group(1)), int(m.group(2)), int(m.group(3))) == (service_id, instance_id, event_id)]

    def decoded(self, gatewayd, service_id, instance_id, event_id, layout):
        """{member: number} of every "decoded" line of this event, in output order."""
        values = []
        for m in gatewayd.matches(_DECODED):
            if (int(m.group(1)), int(m.group(2)), int(m.group(3))) != (service_id, instance_id, event_id):
                continue
            text = m.group(4)
            values.append({name: int(re.search(re.escape(name) + r"=(-?\d+)", text).group(1))
                           for name, _, _ in layout["members"]})
        return values

    def assert_samples_match_the_publisher(self, gatewayd, publisher, ids, type_name, layout, samples=3):
        """At least `samples` samples of event `ids` arrived; each one is a value the publisher
        printed, at the C++ offsets, and gatewayd decoded the same value."""
        # Both lines of a sample are written one after the other by the same thread: wait for both.
        self.assertTrue(gatewayd.wait_until(lambda: len(self.received(gatewayd, *ids)) >= samples and
                                            len(self.decoded(gatewayd, *ids, layout)) >= samples),
                        "fewer than {} samples of {} arrived".format(samples, ids))
        dumps = self.received(gatewayd, *ids)[:samples]
        values = self.decoded(gatewayd, *ids, layout)[:samples]
        for (size, dump), value in zip(dumps, values):
            self.assertEqual(size, layout["size"], "native size of {}".format(type_name))
            self.assertEqual(len(dump), layout["size"])
            # The publisher prints a value right after sending it: its line may still be on the way.
            self.assertTrue(publisher.wait_until(lambda: value in published_values(publisher, type_name), timeout=2.0),
                            "gatewayd decoded {} {}, which {} never published".format(type_name, value, publisher.name))
            for offset, expected in native_bytes(layout, value).items():
                self.assertEqual(dump[offset:offset + len(expected)].hex(" "), expected.hex(" "),
                                 "{} bytes at offset {}".format(type_name, offset))

    # --- one service, one event ------------------------------------------------------

    def test_a_single_event_sample_arrives_with_the_published_values(self):
        """app_a (100/1, DoorStatus, 2 bytes): what mw::com delivers is what app_a published."""
        app_a = self.start_app_a()
        gatewayd = self.start_started_gatewayd()

        self.assert_samples_match_the_publisher(gatewayd, app_a, (100, 1, 1), "DoorStatus", DOOR_STATUS)

    # --- one service, two events -----------------------------------------------------

    def test_the_door_event_of_a_two_event_service_arrives_with_the_published_values(self):
        probe = self.start_probe("probe/Probe1")
        gatewayd = self.start_started_gatewayd(self.write_config(kit.ARGS.probe_gateway_config))

        self.assert_samples_match_the_publisher(gatewayd, probe, (200, 1, 1), "DoorStatus", DOOR_STATUS)

    def test_the_alignment_probe_arrives_in_the_cpp_layout_with_its_padding(self):
        """uint8/uint32/uint8/uint16/uint64/bool: each member at its C++ offset (0, 4, 8, 10, 16, 24),
        32 bytes in total; gatewayd's type compiler computed the same offsets from the JSON."""
        probe = self.start_probe("probe/Probe1")
        gatewayd = self.start_started_gatewayd(self.write_config(kit.ARGS.probe_gateway_config))

        self.assert_samples_match_the_publisher(gatewayd, probe, (200, 1, 2), "AlignmentProbe", ALIGNMENT_PROBE)
        # Readable proof of the two widest members: little-endian, after their padding.
        _, dump = self.received(gatewayd, 200, 1, 2)[0]
        self.assertEqual(dump[4:8].hex(" "), "44 33 22 11", "u32 = 0x11223344 at offset 4")
        self.assertEqual(dump[16:24].hex(" "), "ff ee dd cc bb aa 99 88", "u64 = 0x8899aabbccddeeff at offset 16")

    # --- several services, several instances -----------------------------------------

    def test_two_services_deliver_their_own_samples(self):
        app_a = self.start_app_a()
        probe = self.start_probe("probe/Probe1")
        gatewayd = self.start_started_gatewayd(self.write_config(kit.ARGS.probe_gateway_config))

        self.assert_samples_match_the_publisher(gatewayd, app_a, (100, 1, 1), "DoorStatus", DOOR_STATUS)
        self.assert_samples_match_the_publisher(gatewayd, probe, (200, 1, 2), "AlignmentProbe", ALIGNMENT_PROBE)

    def test_two_instances_deliver_their_own_samples(self):
        probe1 = self.start_probe("probe/Probe1")
        probe2 = self.start_probe("probe/Probe2")
        gatewayd = self.start_started_gatewayd(self.write_config(kit.ARGS.probe_gateway_config))

        self.assert_samples_match_the_publisher(gatewayd, probe1, (200, 1, 2), "AlignmentProbe", ALIGNMENT_PROBE)
        self.assert_samples_match_the_publisher(gatewayd, probe2, (200, 2, 2), "AlignmentProbe", ALIGNMENT_PROBE)

    # --- the serializer side ---------------------------------------------------------

    def test_without_ddsd_no_sample_is_serialized(self):
        """Forwarding is off until ddsd is connected: samples arrive, but none is serialized.
        (The "CDR to ddsd" side is tested with the fake ddsd.)"""
        self.start_probe("probe/Probe1")
        gatewayd = self.start_started_gatewayd(self.write_config(kit.ARGS.probe_gateway_config))

        self.assertTrue(gatewayd.wait_until(lambda: len(self.received(gatewayd, 200, 1, 2)) >= 3))
        self.assertEqual(gatewayd.count("CDR to ddsd"), 0)


if __name__ == "__main__":
    kit.main()
