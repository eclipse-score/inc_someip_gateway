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

"""Host-side tests for the event-exchange payload oracle."""

import ipaddress

from helpers.someip_types import IPv4EndpointOption, L4Protocols, SOMEIPSDEntry, SOMEIPSDEntryType

from event_exchange import someip_peer
from event_exchange.someip_peer import build_ping_body, parse_ping_body
from event_exchange.someip_peer import PeerConfig, SomeIpHostPeer


def test_ping_body_is_pinned_and_counter_specific() -> None:
    body = build_ping_body(0)
    assert len(body) == 64
    assert body[:16] == b"\xd6\xb1\x00\x17\x48\x43\x58\x45\x00\x00\x00\x00\x00\x00\x00\x00"
    assert body[16:20] == b"\x00\x01\x02\x03"
    assert parse_ping_body(body, 0) == 0
    assert parse_ping_body(body, 1) is None
    assert parse_ping_body(body[:-1] + bytes([body[-1] ^ 1]), 0) is None


def test_peer_uses_shared_subscription_capture_and_ack(monkeypatch) -> None:
    cfg = PeerConfig(host_ip="169.254.21.88", dut_ip="169.254.158.190")
    peer = SomeIpHostPeer(cfg)
    peer._sd_sock = object()
    endpoint = IPv4EndpointOption(
        address=ipaddress.IPv4Address(cfg.dut_ip),
        l4proto=L4Protocols.UDP,
        port=32000,
    )
    subscription = SOMEIPSDEntry(
        sd_type=SOMEIPSDEntryType.Subscribe,
        service_id=cfg.rx_service_id,
        instance_id=cfg.rx_instance_id,
        major_version=cfg.major_version,
        ttl=120,
        minver_or_counter=(5 << 16) | cfg.rx_eventgroup_id,
        options_1=(endpoint,),
    )
    sent = []
    monkeypatch.setattr(someip_peer, "capture_unicast_sd_entries", lambda *args, **kwargs: [subscription])
    monkeypatch.setattr(someip_peer, "send_sd_entries", lambda _sock, dest, entries: sent.append((dest, entries)))

    peer._offer_rx_service_until_subscribed()

    assert peer.host_to_dut_subscribed
    assert peer._dut_subscriber == (cfg.dut_ip, endpoint.port)
    ack = sent[-1][1][0]
    assert sent[-1][0] == (cfg.dut_ip, 30490)
    assert ack.sd_type == SOMEIPSDEntryType.SubscribeAck
    assert ack.eventgroup_counter == 5
    assert ack.eventgroup_id == cfg.rx_eventgroup_id


def test_peer_uses_shared_offer_capture_and_subscribe_helper(monkeypatch) -> None:
    cfg = PeerConfig(host_ip="169.254.21.88", dut_ip="169.254.158.190")
    peer = SomeIpHostPeer(cfg)
    offer = SOMEIPSDEntry(
        sd_type=SOMEIPSDEntryType.OfferService,
        service_id=cfg.tx_service_id,
        instance_id=cfg.tx_instance_id,
        major_version=cfg.major_version,
        ttl=120,
        minver_or_counter=0,
    )
    calls = []
    monkeypatch.setattr(someip_peer, "capture_sd_offers", lambda *_args, **_kwargs: [offer])
    monkeypatch.setattr(
        someip_peer,
        "subscribe_and_wait_ack",
        lambda **kwargs: calls.append(kwargs) or object(),
    )

    peer._subscribe_to_dut_tx()

    assert peer.dut_to_host_subscribed
    assert peer.dut_to_host_subscribe_ack
    assert calls[0]["service_id"] == cfg.tx_service_id
    assert calls[0]["ttl"] == 120
