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
"""Integration test of gatewayd's local-service path WITHOUT ddsd.

The real gatewayd and a real mw::com application (app_a, which offers
app_a/DoorStatus) run as separate processes. ddsd is never started: on an ECU the
daemons start in any order, so gatewayd must work on its own until ddsd appears.

Each test checks the log lines and exit codes of the processes.
"""

import signal
import time

import local_service_kit as kit


class LocalServiceWithoutDdsd(kit.LocalServiceTestCase):
    """gatewayd + app_a, no ddsd."""

    def test_starts_and_keeps_running_without_ddsd(self):
        """Config parsing, transport preparation and start, with no peer daemon at all."""
        gatewayd = self.start_gatewayd()

        self.assertTrue(gatewayd.wait_for("Successfully parsed configuration: 1 local and 0 remote services"))
        self.assertTrue(gatewayd.wait_for("[transport] gatewayd prepared 1 services"))
        self.assertTrue(gatewayd.wait_for("GatewayRuntime successfully started"))

        time.sleep(2.0)  # ddsd never comes: gatewayd must keep running
        self.assertTrue(gatewayd.running(), "gatewayd stopped although only ddsd is missing")
        self.assertEqual(gatewayd.count("link up"), 0)

    def test_a_broken_configuration_stops_gatewayd_with_an_error(self):
        """Fail fast: a configuration without provider_id must never start the gateway."""
        gatewayd = self.start_gatewayd(self.write_config(change=lambda config: config.pop("provider_id")))

        self.assertEqual(gatewayd.wait_exit(), 1)
        self.assertTrue(gatewayd.wait_for("Failed to parse DDS Gateway configuration"))
        self.assertEqual(gatewayd.count("GatewayRuntime successfully started"), 0)

    def assert_offer_kept_for_link_up(self, gatewayd):
        """Discovered, kept for link-up, and no error or warning on the way."""
        self.assertTrue(gatewayd.wait_for("Local service offered: service_id=100, instance_id=1"))
        self.assertTrue(gatewayd.wait_for("DDSD not connected: service_id=100, instance_id=1 is offered at link-up"))
        # Waiting for ddsd is the normal start order: it is not a failed registration ...
        self.assertEqual(gatewayd.count("SOCom availability registration failed"), 0)
        # ... and nothing is sent to a transport that has not started yet.
        self.assertEqual(gatewayd.count("SendAvailability() before Start()"), 0)

    def test_discovers_the_local_service_and_keeps_its_offer_for_link_up(self):
        """Discovery: mw::com -> LocalServiceManager; the offer waits for ddsd."""
        gatewayd = self.start_started_gatewayd()

        self.start_app_a()

        self.assert_offer_kept_for_link_up(gatewayd)

    def test_discovers_a_service_that_was_offered_before_gatewayd_started(self):
        """The usual order on an ECU: the application runs before gatewayd starts.

        Discovery starts before the transport (GatewayRuntime steps 8 and 9) and reports
        an already offered service at once, while the transport does not accept calls yet.
        """
        self.start_app_a()

        gatewayd = self.start_started_gatewayd()

        self.assert_offer_kept_for_link_up(gatewayd)

    def test_notices_when_the_local_service_stops_and_comes_back(self):
        """StopOffer and a new offer of the same service, both seen by gatewayd."""
        gatewayd = self.start_started_gatewayd()
        app_a = self.start_app_a()
        self.assertTrue(gatewayd.wait_for("Local service offered: service_id=100, instance_id=1"))

        self.assertIsNotNone(app_a.stop(signal.SIGTERM), "app_a did not stop on SIGTERM")
        self.assertTrue(gatewayd.wait_for("Local service stopped offering: service_id=100, instance_id=1"))

        self.start_app_a()
        self.assertTrue(gatewayd.wait_for("Local service offered: service_id=100, instance_id=1", count=2))

    def test_sigterm_shuts_down_cleanly_with_a_discovered_service(self):
        """Orderly shutdown while a local service is bound: exit code 0, no hang.

        (Without ddsd, gatewayd holds no shared memory of its channel yet, so a check
        for leftovers in /dev/shm belongs to the test with a peer daemon.)
        """
        gatewayd = self.start_started_gatewayd()
        self.start_app_a()
        self.assertTrue(gatewayd.wait_for("Local service offered: service_id=100, instance_id=1"))

        exit_code = gatewayd.stop(signal.SIGTERM, timeout=5.0)

        self.assertEqual(exit_code, 0, "gatewayd did not stop within 5 s, or failed")
        self.assertTrue(gatewayd.wait_for("GatewayRuntime shutdown complete"))


if __name__ == "__main__":
    kit.main()
