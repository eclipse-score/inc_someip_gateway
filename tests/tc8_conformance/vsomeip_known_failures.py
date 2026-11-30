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
"""Known failures of the vsomeip stack used by the upstream DUT (someipd).

Keys are the pytest node id without its directory (``file.py::Class::test``, ``file.py::test``
outside a class, with a ``[param]`` id if parametrized). Loaded with ``-p vsomeip_known_failures``.
Another stack supplies its own list, or runs without one for plain pass or fail.
"""

import pytest

from helpers.known_failures import apply_known_failures

KNOWN_FAILURES = {
    "test_sd_subscribe_options.py::TestSDSubscribeEndpointOptions::test_ets_154_unexisting_ipv4_address": (
        "TC8-SDO-004 / OA ETS_154: a SubscribeEventgroup with an non-existent IPv4 address in the "
        "Endpoint Option is expected to be answered with a SubscribeEventgroupNAck. "
        "Observed: no NAck is received"
    ),
    "test_sd_subscribe_options.py::TestSDSubscribeEndpointOptions::test_ets_172_unicast_subscribe_option_indexes": (
        "TC8-SDO-007 / OA ETS_172: unicast SubscribeEventgroup messages with the option settings "
        "(index1stOptions 0, index2ndOptions 1, numOfOptions1 1, numOfOptions2 1) and "
        "(0, 0, 2, 0) are each expected to be answered with a unicast "
        "SubscribeEventgroupAck. Observed: no Ack is received for either"
    ),
    "test_sd_initial_fields.py::TestEts086::test_ets_086_events_and_fields_all_2": (
        "TC8-SDI-001 / OA ETS_086: after SubscribeEventgroupAck the DUT sends the initial events 0x8005, 0x8006 and 0x8007 "
        "to the subscriber. Observed: they are not received when the subscription follows their one-time "
        "publication by the DUT application."
    ),
    "test_sd_initial_fields.py::TestEts087::test_ets_087_events_and_fields_unreliable_5": (
        "TC8-SDI-002 / OA ETS_087: after SubscribeEventgroupAck the DUT sends the initial events 0x8005, 0x8006 and 0x8007 "
        "to the subscriber. Observed: they are not received when the subscription follows their one-time "
        "publication by the DUT application."
    ),
    "test_sd_initial_fields.py::TestEts093::test_ets_093_reboot_detection_multicast_and_unicast": (
        "TC8-SDI-003 / OA ETS_093: the initial event 0x8005 is expected after a new subscription and again after the "
        "client reboot (Session ID 1). Observed: 0x8005 is received only after the first subscription of part A, "
        "not after Session ID 1 in part A, nor after Session IDs 4 and 1 in part B."
    ),
    "test_sd_malformed.py::TestSDMalformedArrays::test_ets_123_length_of_entry_array_longer_than_message_allows": (
        "TC8-SDX-008 / OA ETS_123: a SubscribeEventgroup with an Entries Array length exceeding the total length of the message is expected to be "
        "answered with a SubscribeEventgroupNAck. Observed: no NAck is received. "
        "AUTOSAR PRS_SOMEIPSD_00803 requires a message whose Entries Array exceeds the message size to be discarded "
        "without further actions, which conflicts with this expectation."
    ),
    "test_sd_malformed.py::TestSDMalformedArrays::test_ets_124_length_of_entry_array_too_long": (
        "TC8-SDX-009 / OA ETS_124: a SubscribeEventgroup with an Entries Array length exceeding the total length of the message by at least 20 bytes is expected to be "
        "answered with a SubscribeEventgroupNAck. Observed: no NAck is received. "
        "AUTOSAR PRS_SOMEIPSD_00803 requires a message whose Entries Array exceeds the message size to be discarded "
        "without further actions, which conflicts with this expectation."
    ),
    "test_sd_malformed.py::TestSDMalformedArrays::test_ets_125_length_of_entry_array_too_short": (
        "TC8-SDX-010 / OA ETS_125: a SubscribeEventgroup with an Entries Array length less than the sum of the lengths indicated by each option is expected to be "
        "answered with a SubscribeEventgroupNAck. Observed: no NAck is received"
    ),
    "test_sd_malformed.py::TestSDMalformedOptionsAndHeader::test_ets_178_subscribe_using_wrong_someip_messageid": (
        "TC8-SDX-021 / OA ETS_178: a SubscribeEventgroup whose SOME/IP header carries a wrong Message ID for Service Discovery "
        "is expected to be answered with a SubscribeEventgroupNAck. Observed: no NAck is received"
    ),
    "test_service_discovery.py::TestSDSubscribeLifecycleAdvanced::test_ets_107_consider_entries_order": (
        "TC8-SDLC-004 / OA ETS_107: the initial fields 0x8005 to 0x8007 are expected after the subscription. "
        "Observed: they are not received after the subscription."
    ),
    "test_service_discovery.py::TestSDSubscribeLifecycleAdvanced::test_ets_120_events_sent_to_endpoint_option_port": (
        "TC8-SDLC-005 / OA ETS_120: the initial fields 0x8005 to 0x8007 are expected after the subscription. "
        "Observed: they are not received after the subscription."
    ),
    "test_service_discovery.py::TestSDSubscribeLifecycleAdvanced::test_ets_155_resubscribe_after_stop": (
        "TC8-SDLC-007 / OA ETS_155: the initial fields 0x8005 to 0x8007 are expected after the subscription. "
        "Observed: they are not received after the subscription."
    ),
    "test_service_discovery.py::TestSDFindServiceAdvanced::test_ets_130_multicast_findservice_unicast_flag_clear": (
        "TC8-SDLC-013 / OA ETS_130: a multicast FindService with the Unicast Flag cleared is expected to be "
        "answered with a unicast OfferService. "
        "Observed: no unicast OfferService is received"
    ),
}


# Run before -k, -m and --deselect remove items, so a deselected entry is not reported as stale.
@pytest.hookimpl(tryfirst=True)
def pytest_collection_modifyitems(items: list[pytest.Item]) -> None:
    apply_known_failures(items, KNOWN_FAILURES)
