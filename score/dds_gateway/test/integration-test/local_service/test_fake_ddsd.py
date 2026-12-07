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
"""gatewayd with a fake ddsd: the link, the offers, and the serialized samples.

The fake ddsd (fake_ddsd.cpp) runs the real SocomTransport in the ddsd role, with the same
gateway configuration, but without DDS. It prints what reaches it:
  "[fake_ddsd] link up" / "[fake_ddsd] link down"
  "[fake_ddsd] service 20001_200_1 available" / "... not available"
  "[fake_ddsd] data 20001_200_1 event 2, 32 bytes: <hex>"     (the CDR, without the 12-byte header)

gatewayd prints, for every sample it serializes (Debug level):
  "[gatewayd] CDR to ddsd: service_id=<s>, instance_id=<i>, event_id=<e>, bytes=<n>: <hex>"

The expected XCDR1 bytes are computed by the test itself (kit.xcdr1_bytes()), from the values the
applications printed, independently of gatewayd's serializer.
"""

import os
import signal
import unittest

import local_service_kit as kit

_GATEWAYD_CDR = (r"\[gatewayd\]CDRtoddsd:service_id=(\d+),instance_id=(\d+),event_id=(\d+),"
                 r"bytes=(\d+):([0-9a-f]*)")
_FAKE_DATA = r"\[fake_ddsd\]data(\d+)_(\d+)_(\d+)event(\d+),(\d+)bytes:([0-9a-f]*)"
_PROVIDER = 20001  # provider_id of the gateway configurations


class WithFakeDdsd(kit.LocalServiceTestCase):
    """gatewayd, applications and a fake ddsd."""

    def logging_config(self):
        return kit.ARGS.debug_logging_config

    # --- helpers ---------------------------------------------------------------------

    def probe_config(self):
        """One configuration file for gatewayd AND the fake ddsd: the same channel and services."""
        return self.write_config(kit.ARGS.probe_gateway_config)

    def start_linked(self, config):
        """gatewayd and a fake ddsd, once both see the link."""
        gatewayd = self.start_started_gatewayd(config)
        fake = self.start_fake_ddsd(config)
        self.assertTrue(fake.wait_for("[fake_ddsd] link up"), "the fake ddsd saw no link")
        self.assertTrue(gatewayd.wait_for("[transport] gatewayd: link up"), "gatewayd saw no link")
        return gatewayd, fake

    def cdr_from_gatewayd(self, gatewayd, ids):
        return [m.group(5) for m in gatewayd.matches(_GATEWAYD_CDR)
                if (int(m.group(1)), int(m.group(2)), int(m.group(3))) == ids]

    def cdr_at_fake(self, fake, ids):
        service_id, instance_id, event_id = ids
        return [m.group(6) for m in fake.matches(_FAKE_DATA)
                if (int(m.group(1)), int(m.group(2)), int(m.group(3)), int(m.group(4))) ==
                (_PROVIDER, service_id, instance_id, event_id)]

    def assert_serialized_like_the_publisher(self, gatewayd, fake, publisher, ids, type_name, layout, samples=3):
        """At least `samples` samples of event `ids` were serialized by gatewayd and reached the fake
        ddsd; each one is the XCDR1 encoding of a value the publisher printed, and the fake ddsd
        received exactly the bytes that gatewayd serialized."""
        self.assertTrue(fake.wait_until(lambda: len(self.cdr_at_fake(fake, ids)) >= samples),
                        "fewer than {} samples of {} reached the fake ddsd".format(samples, ids))
        received = self.cdr_at_fake(fake, ids)[:samples]
        serialized = self.cdr_from_gatewayd(gatewayd, ids)
        for cdr in received:
            self.assertIn(cdr, serialized, "the fake ddsd received bytes that gatewayd did not serialize")

            def expected():
                return {kit.xcdr1_bytes(layout, value).hex() for value in kit.published_values(publisher, type_name)}

            # The publisher prints a value right after sending it: its line may still be on the way.
            self.assertTrue(publisher.wait_until(lambda: cdr in expected(), timeout=2.0),
                            "{} {} is not the XCDR1 of any published value; expected one of {}".format(
                                type_name, cdr, sorted(expected())[:3]))

    # --- the link and the offers -----------------------------------------------------

    def test_the_offer_kept_without_ddsd_is_published_at_link_up(self):
        """The second half of problem (b): an offer waits for ddsd, and is published at link-up."""
        config = self.probe_config()
        self.start_probe("probe/Probe1")
        gatewayd = self.start_started_gatewayd(config)
        self.assertTrue(gatewayd.wait_for("DDSD not connected: service_id=200, instance_id=1 is offered at link-up"))

        fake = self.start_fake_ddsd(config)

        self.assertTrue(fake.wait_for("[fake_ddsd] link up"))
        self.assertTrue(fake.wait_for("[fake_ddsd] service 20001_200_1 available"))
        self.assertTrue(gatewayd.wait_for("[transport] gatewayd: offered 20001_200_1"))
        self.assertEqual(gatewayd.count("SOCom availability registration failed"), 0)

    def test_with_ddsd_first_an_offer_and_a_stop_offer_reach_ddsd(self):
        config = self.probe_config()
        gatewayd, fake = self.start_linked(config)

        probe = self.start_probe("probe/Probe1")
        self.assertTrue(fake.wait_for("[fake_ddsd] service 20001_200_1 available"))

        self.assertIsNotNone(probe.stop(signal.SIGTERM), "the probe did not stop")
        self.assertTrue(fake.wait_for("[fake_ddsd] service 20001_200_1 not available"))
        self.assertTrue(gatewayd.wait_for("[transport] gatewayd: withdrew 20001_200_1"))

    # --- serialization: what gatewayd sends, byte by byte ----------------------------

    def test_a_single_event_service_is_serialized_and_delivered(self):
        """app_a's DoorStatus (100/1): XCDR1 is 00 01 00 00 + door_id + is_open + 2 padding bytes."""
        config = self.write_config()  # gateway_config.json: app_a only
        app_a = self.start_app_a()
        gatewayd, fake = self.start_linked(config)

        self.assert_serialized_like_the_publisher(gatewayd, fake, app_a, (100, 1, 1), "DoorStatus", kit.DOOR_STATUS)

    def test_both_events_of_a_service_are_serialized_with_their_alignment(self):
        """Probe1: DoorStatus (8 bytes of XCDR1) and AlignmentProbe (32 bytes: the u32 aligned to 4,
        the u16 to 2, the u64 to 8, counted from the start of the CDR body)."""
        config = self.probe_config()
        probe = self.start_probe("probe/Probe1")
        gatewayd, fake = self.start_linked(config)

        self.assert_serialized_like_the_publisher(gatewayd, fake, probe, (200, 1, 1), "DoorStatus", kit.DOOR_STATUS)
        self.assert_serialized_like_the_publisher(gatewayd, fake, probe, (200, 1, 2), "AlignmentProbe",
                                                  kit.ALIGNMENT_PROBE)
        # Readable proof of the layout: header, u8_first + 3 padding, u32, u8_second + 1, u16 + 4, u64, flag + 3.
        cdr = bytes.fromhex(self.cdr_at_fake(fake, (200, 1, 2))[0])
        self.assertEqual(len(cdr), 32)
        self.assertEqual(cdr[0:4].hex(), "00010000", "XCDR1 little-endian encapsulation header")
        self.assertEqual(cdr[8:12].hex(), "44332211", "u32 at body offset 4")
        self.assertEqual(cdr[20:28].hex(), "ffeeddccbbaa9988", "u64 at body offset 16 (8-aligned)")

    def test_two_services_are_serialized_and_delivered_separately(self):
        config = self.probe_config()
        app_a = self.start_app_a()
        probe = self.start_probe("probe/Probe1")
        gatewayd, fake = self.start_linked(config)

        self.assert_serialized_like_the_publisher(gatewayd, fake, app_a, (100, 1, 1), "DoorStatus", kit.DOOR_STATUS)
        self.assert_serialized_like_the_publisher(gatewayd, fake, probe, (200, 1, 2), "AlignmentProbe",
                                                  kit.ALIGNMENT_PROBE)

    def test_two_instances_are_serialized_and_delivered_separately(self):
        config = self.probe_config()
        probe1 = self.start_probe("probe/Probe1")
        probe2 = self.start_probe("probe/Probe2")
        gatewayd, fake = self.start_linked(config)

        self.assert_serialized_like_the_publisher(gatewayd, fake, probe1, (200, 1, 2), "AlignmentProbe",
                                                  kit.ALIGNMENT_PROBE)
        self.assert_serialized_like_the_publisher(gatewayd, fake, probe2, (200, 2, 2), "AlignmentProbe",
                                                  kit.ALIGNMENT_PROBE)

    # --- a ddsd crash, and the shutdown ----------------------------------------------

    def test_a_killed_ddsd_is_noticed_and_a_restarted_one_gets_the_offer_and_data_again(self):
        """SIGKILL: no clean-up in the fake ddsd. gatewayd must see link down and keep running
        (gap G19: it does not ignore SIGPIPE), and a new ddsd must get the offer and data again."""
        config = self.probe_config()
        probe = self.start_probe("probe/Probe1")
        gatewayd, fake = self.start_linked(config)
        self.assertTrue(fake.wait_for("[fake_ddsd] service 20001_200_1 available"))

        self.assertEqual(fake.stop(signal.SIGKILL, timeout=5.0), -signal.SIGKILL)
        self.assertTrue(gatewayd.wait_for("[transport] gatewayd: link down"), "gatewayd did not notice the dead ddsd")
        self.assertTrue(gatewayd.running(), "gatewayd died when ddsd was killed (exit code {})".format(
            gatewayd.proc.returncode))

        new_fake = self.start_fake_ddsd(config, name="fake_ddsd_restarted")
        self.assertTrue(new_fake.wait_for("[fake_ddsd] link up"))
        self.assertTrue(new_fake.wait_for("[fake_ddsd] service 20001_200_1 available"))
        self.assert_serialized_like_the_publisher(gatewayd, new_fake, probe, (200, 1, 2), "AlignmentProbe",
                                                  kit.ALIGNMENT_PROBE)

    def test_gatewayd_survives_when_ddsd_stops_while_samples_flow(self):
        """Gap G19: ddsd stops (orderly, SIGTERM) while gatewayd forwards samples. gatewayd may still
        write once to the closed socket; without SIGPIPE ignored, the kernel kills it (exit code -13,
        seen in 2 of 6 runs). Five rounds, each with a fresh gatewayd, so that samples flow in each
        round (see the next test for why a gatewayd cannot be reused)."""
        config = self.probe_config()
        probe = self.start_probe("probe/Probe1")
        for round_number in range(5):
            gatewayd = self.start_started_gatewayd(config)
            fake = self.start_fake_ddsd(config, name="fake_ddsd_{}".format(round_number))
            self.assertTrue(fake.wait_for("[fake_ddsd] link up"))
            self.assert_serialized_like_the_publisher(gatewayd, fake, probe, (200, 1, 2), "AlignmentProbe",
                                                      kit.ALIGNMENT_PROBE, samples=1)

            self.assertEqual(fake.stop(signal.SIGTERM, timeout=5.0), 0)
            self.assertTrue(gatewayd.wait_for("[transport] gatewayd: link down"))
            gatewayd.wait_exit(timeout=1.0)  # gives a SIGPIPE time to strike
            self.assertTrue(gatewayd.running(), "gatewayd died after ddsd stopped (round {}, exit code {}; "
                                                "-13 is SIGPIPE)".format(round_number, gatewayd.proc.returncode))
            self.assertEqual(gatewayd.stop(signal.SIGTERM, timeout=5.0), 0)

    @unittest.expectedFailure
    def test_data_flows_again_after_an_orderly_ddsd_restart(self):
        """KNOWN BUG (found 2026-11-17): after ddsd stops orderly (SIGTERM) while samples flow, every
        slot of the service's pool stays in use in gatewayd ("No available slots for allocation"), so
        a restarted ddsd links and sees the offer, but never gets data again. Also with 8 slots.
        After a SIGKILL, data flows again (see the crash test). Probably the gateway IPC binding,
        like gap G4. Marked expectedFailure: this test reports "unexpected success" once fixed."""
        config = self.probe_config()
        probe = self.start_probe("probe/Probe1")
        gatewayd, fake = self.start_linked(config)
        self.assert_serialized_like_the_publisher(gatewayd, fake, probe, (200, 1, 2), "AlignmentProbe",
                                                  kit.ALIGNMENT_PROBE, samples=1)
        self.assertEqual(fake.stop(signal.SIGTERM, timeout=5.0), 0)
        self.assertTrue(gatewayd.wait_for("[transport] gatewayd: link down"))

        new_fake = self.start_fake_ddsd(config, name="fake_ddsd_restarted")
        self.assertTrue(new_fake.wait_for("[fake_ddsd] service 20001_200_1 available"))
        self.assert_serialized_like_the_publisher(gatewayd, new_fake, probe, (200, 1, 2), "AlignmentProbe",
                                                  kit.ALIGNMENT_PROBE, samples=1)

    def test_an_orderly_shutdown_leaves_no_shared_memory_of_the_channel(self):
        """With link and data, SIGTERM to gatewayd and to the fake ddsd: both exit with 0, the fake
        ddsd sees link down, and no /dev/shm file of this test's channel is left."""
        config = self.probe_config()
        probe = self.start_probe("probe/Probe1")
        gatewayd, fake = self.start_linked(config)
        self.assert_serialized_like_the_publisher(gatewayd, fake, probe, (200, 1, 2), "AlignmentProbe",
                                                  kit.ALIGNMENT_PROBE, samples=1)
        self.assertTrue([name for name in os.listdir("/dev/shm") if self.channel in name],
                        "while linked, the transport has shared memory named after the channel")

        self.assertEqual(gatewayd.stop(signal.SIGTERM, timeout=5.0), 0)
        self.assertTrue(fake.wait_for("[fake_ddsd] link down"))
        self.assertEqual(fake.stop(signal.SIGTERM, timeout=5.0), 0)

        left = [name for name in os.listdir("/dev/shm") if self.channel in name]
        self.assertEqual(left, [], "shared memory left behind")


if __name__ == "__main__":
    kit.main()
