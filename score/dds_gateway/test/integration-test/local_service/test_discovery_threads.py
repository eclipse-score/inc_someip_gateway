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
"""Which thread runs gatewayd's discovery callback, and when (no ddsd).

mw::com's StartFindService() calls the callback in one of two ways:
- sync:  the service is already offered. The callback runs at once, INSIDE StartFindService(),
         on the calling thread: gatewayd's main thread, during GatewayRuntime::Start() step 8.
- async: the service is offered later. LoLa's discovery thread calls the callback.

gatewayd logs at Debug level (logging_debug.json):
  "[gatewayd] main thread: tid=<id>"
  "[gatewayd] StartFindService: service_id=<s>, instance_id=<i>, tid=<id>"
  "[gatewayd] Discovery callback: service_id=<s>, instance_id=<i>, handles=<n>, tid=<id>, mode=sync|async"
  "[gatewayd] Receive handler: service_id=<s>, instance_id=<i>, event_id=<e>, tid=<id>"

Services (mw_com_config.json / gateway_config_probe.json):
  app_a/DoorStatus  100/1  one event   (DoorEvent)
  probe/Probe1      200/1  two events  (DoorEvent = 1, ProbeEvent = 2)
  probe/Probe2      200/2  two events  (a second instance of the same service type)
"""

import local_service_kit as kit

_MAIN_THREAD = r"\[gatewayd\]mainthread:tid=(\d+)"
_START_FIND_SERVICE = r"\[gatewayd\]StartFindService:service_id=(\d+),instance_id=(\d+),tid=(\d+)"
_DISCOVERY = (r"\[gatewayd\]Discoverycallback:service_id=(\d+),instance_id=(\d+),handles=(\d+),"
              r"tid=(\d+),mode=(sync|async)")
_RECEIVE = r"\[gatewayd\]Receivehandler:service_id=(\d+),instance_id=(\d+),event_id=(\d+),tid=(\d+)"


class DiscoveryThreads(kit.LocalServiceTestCase):
    """Sync and async discovery callbacks, with thread ids, for one or several services."""

    def logging_config(self):
        return kit.ARGS.debug_logging_config

    # --- helpers ---------------------------------------------------------------------

    def start_gatewayd_for_probes(self):
        return self.start_started_gatewayd(self.write_config(kit.ARGS.probe_gateway_config))

    def main_thread_id(self, gatewayd):
        found = gatewayd.matches(_MAIN_THREAD)
        self.assertEqual(len(found), 1, "gatewayd must log its main thread once")
        return int(found[0].group(1))

    def discovery_callbacks(self, gatewayd, service_id, instance_id):
        """(tid, mode) of every callback that reported the service as offered (handles > 0)."""
        return [(int(m.group(4)), m.group(5)) for m in gatewayd.matches(_DISCOVERY)
                if int(m.group(1)) == service_id and int(m.group(2)) == instance_id and int(m.group(3)) > 0]

    def wait_for_offer(self, gatewayd, service_id, instance_id):
        """The (tid, mode) of the first callback that reports the service as offered."""
        self.assertTrue(
            gatewayd.wait_until(lambda: self.discovery_callbacks(gatewayd, service_id, instance_id)),
            "no discovery callback for {}/{}".format(service_id, instance_id))
        return self.discovery_callbacks(gatewayd, service_id, instance_id)[0]

    def assert_sync_on_main_thread(self, gatewayd, service_id, instance_id):
        tid, mode = self.wait_for_offer(gatewayd, service_id, instance_id)
        self.assertEqual(mode, "sync", "{}/{} was offered before StartFindService()".format(service_id, instance_id))
        self.assertEqual(tid, self.main_thread_id(gatewayd), "a sync callback runs on the calling (main) thread")

    def assert_async_on_another_thread(self, gatewayd, service_id, instance_id):
        tid, mode = self.wait_for_offer(gatewayd, service_id, instance_id)
        self.assertEqual(mode, "async", "{}/{} was offered after StartFindService()".format(service_id, instance_id))
        self.assertNotEqual(tid, self.main_thread_id(gatewayd), "an async callback runs on mw::com's thread")

    def assert_every_search_starts_on_the_main_thread(self, gatewayd):
        main_tid = self.main_thread_id(gatewayd)
        searches = gatewayd.matches(_START_FIND_SERVICE)
        self.assertEqual(len(searches), 3, "one StartFindService() per configured local service")
        for match in searches:
            self.assertEqual(int(match.group(3)), main_tid)

    # --- single service --------------------------------------------------------------

    def test_a_service_offered_before_gatewayd_is_reported_inside_start_find_service(self):
        """sync: the callback runs on the main thread, before StartDiscovery() returns."""
        self.start_probe("probe/Probe1")

        gatewayd = self.start_gatewayd_for_probes()

        self.assert_sync_on_main_thread(gatewayd, 200, 1)
        self.assert_every_search_starts_on_the_main_thread(gatewayd)
        # Inside step 8: the callback (and its offer) comes before step 9 starts the transport.
        offered = gatewayd.first_index("Local service offered: service_id=200, instance_id=1")
        transport_start = gatewayd.first_index("Activating SOCom transport communication")
        self.assertIsNotNone(offered)
        self.assertLess(offered, transport_start)

    def test_a_service_offered_after_gatewayd_is_reported_on_another_thread(self):
        """async: LoLa's discovery thread runs the callback, while the main thread waits."""
        gatewayd = self.start_gatewayd_for_probes()

        self.start_probe("probe/Probe1")

        self.assert_async_on_another_thread(gatewayd, 200, 1)
        self.assertTrue(gatewayd.wait_for("Local service offered: service_id=200, instance_id=1"))

    # --- several services, several instances -----------------------------------------

    def test_two_services_offered_before_gatewayd_are_both_reported_synchronously(self):
        """Each StartFindService() reports its own service, each on the main thread."""
        self.start_app_a()
        self.start_probe("probe/Probe1")

        gatewayd = self.start_gatewayd_for_probes()

        self.assert_sync_on_main_thread(gatewayd, 100, 1)
        self.assert_sync_on_main_thread(gatewayd, 200, 1)

    def test_two_services_in_mixed_order_are_reported_independently(self):
        """Service 100 before gatewayd (sync), service 200 after it (async)."""
        self.start_app_a()
        gatewayd = self.start_gatewayd_for_probes()

        self.start_probe("probe/Probe1")

        self.assert_sync_on_main_thread(gatewayd, 100, 1)
        self.assert_async_on_another_thread(gatewayd, 200, 1)

    def test_two_instances_of_one_service_in_mixed_order_are_reported_independently(self):
        """Instance 1 before gatewayd (sync), instance 2 after it (async): one search each."""
        self.start_probe("probe/Probe1")
        gatewayd = self.start_gatewayd_for_probes()
        self.assertEqual(self.discovery_callbacks(gatewayd, 200, 2), [], "instance 2 is not offered yet")

        self.start_probe("probe/Probe2")

        self.assert_sync_on_main_thread(gatewayd, 200, 1)
        self.assert_async_on_another_thread(gatewayd, 200, 2)
        self.assertTrue(gatewayd.wait_for("Local service offered: service_id=200, instance_id=2"))

    # --- several events --------------------------------------------------------------

    def test_a_service_with_two_events_has_one_discovery_and_one_receive_handler_per_event(self):
        """Discovery is per service instance; samples arrive per event, on mw::com's threads."""
        self.start_probe("probe/Probe1")
        gatewayd = self.start_gatewayd_for_probes()
        self.assert_sync_on_main_thread(gatewayd, 200, 1)

        def receive_threads(event_id):
            return {int(m.group(4)) for m in gatewayd.matches(_RECEIVE)
                    if (int(m.group(1)), int(m.group(2)), int(m.group(3))) == (200, 1, event_id)}

        self.assertTrue(gatewayd.wait_until(lambda: receive_threads(1) and receive_threads(2)),
                        "both events must reach their receive handlers")
        self.assertEqual(len(self.discovery_callbacks(gatewayd, 200, 1)), 1, "one discovery for both events")
        main_tid = self.main_thread_id(gatewayd)
        self.assertNotIn(main_tid, receive_threads(1) | receive_threads(2),
                         "samples are delivered on mw::com's threads, never on the main thread")


if __name__ == "__main__":
    kit.main()
