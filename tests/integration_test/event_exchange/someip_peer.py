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

"""Host-side endpoint for the bidirectional event-exchange integration test."""

import ipaddress
import socket
import struct
import time
from dataclasses import dataclass
from typing import List, Optional

from helpers.constants import SD_MULTICAST_ADDR, SD_PORT
from helpers.event_helpers import capture_notifications, subscribe_and_wait_ack
from helpers.sd_helpers import capture_sd_offers
from helpers.sd_sender import capture_unicast_sd_entries, open_sender_socket, send_sd_entries
from helpers.someip_types import (
    IPv4EndpointOption,
    L4Protocols,
    SOMEIPHeader,
    SOMEIPMessageType,
    SOMEIPReturnCode,
    SOMEIPSDEntry,
    SOMEIPSDEntryType,
)

PAYLOAD_MARKER = 0x455843481700B1D6
PING_BODY_SIZE = 64


def build_ping_body(counter: int) -> bytes:
    marker_counter = struct.pack("<QQ", PAYLOAD_MARKER, counter)
    padding = bytes((counter + i) & 0xFF for i in range(PING_BODY_SIZE - 16))
    return marker_counter + padding


def parse_ping_body(payload: bytes, expected_counter: int) -> Optional[int]:
    if len(payload) != PING_BODY_SIZE:
        return None
    marker, counter = struct.unpack_from("<QQ", payload)
    if marker != PAYLOAD_MARKER or counter != expected_counter:
        return None
    return expected_counter if payload == build_ping_body(expected_counter) else None


@dataclass
class PeerConfig:
    host_ip: str
    dut_ip: str
    major_version: int = 1
    tx_service_id: int = 0x1234
    tx_instance_id: int = 1
    tx_eventgroup_id: int = 0x8001
    tx_event_id: int = 0x8001
    tx_expected_samples: int = 10
    rx_service_id: int = 0x1235
    rx_instance_id: int = 1
    rx_eventgroup_id: int = 0x8002
    rx_event_id: int = 0x8002
    rx_notification_count: int = 10
    rx_notification_interval_s: float = 0.05
    sd_timeout_s: float = 30.0
    rx_notification_port: int = 31334
    tx_notification_port: int = 31335


class SomeIpHostPeer:
    """Offer the host RX service and subscribe to the DUT TX service sequentially."""

    def __init__(self, cfg: PeerConfig):
        self._cfg = cfg
        self._sd_sock: Optional[socket.socket] = None
        self._subscribe_sock: Optional[socket.socket] = None
        self._rx_notif_sock: Optional[socket.socket] = None
        self._tx_notif_sock: Optional[socket.socket] = None
        self._dut_subscriber: Optional[tuple[str, int]] = None
        self.dut_to_host_subscribed = False
        self.dut_to_host_subscribe_ack = False
        self.dut_to_host_valid_samples: List[int] = []
        self.host_to_dut_subscribed = False
        self.host_to_dut_sent = 0
        self.errors: List[str] = []

    def __enter__(self) -> "SomeIpHostPeer":
        self.start()
        return self

    def __exit__(self, exc_type, exc, tb) -> None:
        self.stop()

    def start(self) -> None:
        try:
            self._rx_notif_sock = self._open_udp_socket(self._cfg.rx_notification_port)
            self._tx_notif_sock = self._open_udp_socket(self._cfg.tx_notification_port)
            self._sd_sock = open_sender_socket(self._cfg.host_ip)
            self._offer_rx_service_until_subscribed()
            self._sd_sock.close()
            self._sd_sock = None
            self._subscribe_to_dut_tx()
        except Exception:
            self.stop()
            raise

    def stop(self) -> None:
        for attr in ("_sd_sock", "_subscribe_sock", "_rx_notif_sock", "_tx_notif_sock"):
            sock = getattr(self, attr)
            setattr(self, attr, None)
            if sock is not None:
                sock.close()

    def _open_udp_socket(self, port: int) -> socket.socket:
        sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        sock.bind((self._cfg.host_ip, port))
        return sock

    def _offer_rx_service_until_subscribed(self) -> None:
        endpoint = IPv4EndpointOption(
            address=ipaddress.IPv4Address(self._cfg.host_ip),
            l4proto=L4Protocols.UDP,
            port=self._cfg.tx_notification_port,
        )
        offer = SOMEIPSDEntry(
            sd_type=SOMEIPSDEntryType.OfferService,
            service_id=self._cfg.rx_service_id,
            instance_id=self._cfg.rx_instance_id,
            major_version=self._cfg.major_version,
            ttl=120,
            minver_or_counter=0,
            options_1=(endpoint,),
        )
        sd_sock = self._sd_sock
        if sd_sock is None:
            raise RuntimeError("SD socket is not open")

        def send_offer() -> None:
            send_sd_entries(sd_sock, (SD_MULTICAST_ADDR, SD_PORT), (offer,))

        send_offer()
        subscriptions = capture_unicast_sd_entries(
            sd_sock,
            filter_types=(SOMEIPSDEntryType.Subscribe,),
            timeout_secs=self._cfg.sd_timeout_s,
            resend=send_offer,
            resend_interval_secs=1.0,
            max_results=1,
        )
        subscription = next(
            (
                entry
                for entry in subscriptions
                if entry.service_id == self._cfg.rx_service_id
                and entry.instance_id == self._cfg.rx_instance_id
                and entry.eventgroup_id == self._cfg.rx_eventgroup_id
                and entry.major_version == self._cfg.major_version
                and entry.ttl > 0
            ),
            None,
        )
        if subscription is None:
            raise TimeoutError("DUT did not subscribe to the host RX service")

        subscriber = next(
            (
                option
                for option in subscription.options
                if isinstance(option, IPv4EndpointOption) and option.l4proto == L4Protocols.UDP
            ),
            None,
        )
        if subscriber is None:
            raise ValueError("DUT subscription has no UDP endpoint")

        ack = SOMEIPSDEntry(
            sd_type=SOMEIPSDEntryType.SubscribeAck,
            service_id=self._cfg.rx_service_id,
            instance_id=self._cfg.rx_instance_id,
            major_version=self._cfg.major_version,
            ttl=120,
            minver_or_counter=(subscription.eventgroup_counter << 16) | self._cfg.rx_eventgroup_id,
        )
        send_sd_entries(sd_sock, (self._cfg.dut_ip, SD_PORT), (ack,))
        self._dut_subscriber = (str(subscriber.address), subscriber.port)
        self.host_to_dut_subscribed = True

    def _subscribe_to_dut_tx(self) -> None:
        deadline = time.monotonic() + self._cfg.sd_timeout_s
        while time.monotonic() < deadline:
            try:
                offers = capture_sd_offers(
                    self._cfg.host_ip,
                    timeout_secs=min(1.0, deadline - time.monotonic()),
                )
            except TimeoutError:
                continue
            if any(
                entry.service_id == self._cfg.tx_service_id
                and entry.instance_id == self._cfg.tx_instance_id
                and entry.major_version == self._cfg.major_version
                and entry.ttl > 0
                for entry in offers
            ):
                break
        else:
            raise TimeoutError("DUT did not offer the TX service")

        self._subscribe_sock = subscribe_and_wait_ack(
            tester_ip=self._cfg.host_ip,
            host_ip=self._cfg.dut_ip,
            sd_port=SD_PORT,
            service_id=self._cfg.tx_service_id,
            instance_id=self._cfg.tx_instance_id,
            eventgroup_id=self._cfg.tx_eventgroup_id,
            major_version=self._cfg.major_version,
            notif_port=self._cfg.rx_notification_port,
            timeout_secs=5.0,
            ttl=120,
        )
        self.dut_to_host_subscribed = True
        self.dut_to_host_subscribe_ack = True

    def release_rx_notifications(self) -> None:
        if self._dut_subscriber is None:
            self.errors.append("DUT RX endpoint was not captured")
            return
        for counter in range(self._cfg.rx_notification_count):
            packet = SOMEIPHeader(
                service_id=self._cfg.rx_service_id,
                method_id=self._cfg.rx_event_id,
                client_id=0,
                session_id=counter + 1,
                interface_version=self._cfg.major_version,
                message_type=SOMEIPMessageType.NOTIFICATION,
                return_code=SOMEIPReturnCode.E_OK,
                payload=build_ping_body(counter),
            ).build()
            self._tx_notif_sock.sendto(packet, self._dut_subscriber)
            self.host_to_dut_sent += 1
            time.sleep(self._cfg.rx_notification_interval_s)

    def wait_for_tx_samples(self, timeout_s: float) -> bool:
        messages = capture_notifications(
            self._rx_notif_sock,
            event_id=self._cfg.tx_event_id,
            service_id=self._cfg.tx_service_id,
            count=self._cfg.tx_expected_samples,
            timeout_secs=timeout_s,
        )
        for counter, message in enumerate(messages):
            if (
                message.message_type != SOMEIPMessageType.NOTIFICATION
                or message.interface_version != self._cfg.major_version
                or message.return_code != SOMEIPReturnCode.E_OK
            ):
                self.errors.append(f"invalid TX notification header for counter {counter}")
                break
            parsed = parse_ping_body(message.payload, counter)
            if parsed is None:
                self.errors.append(f"invalid TX payload for counter {counter}")
                break
            self.dut_to_host_valid_samples.append(parsed)
        if len(self.dut_to_host_valid_samples) != self._cfg.tx_expected_samples:
            self.errors.append(
                f"received {len(self.dut_to_host_valid_samples)}/"
                f"{self._cfg.tx_expected_samples} DUT notifications"
            )
        return not self.errors


__all__ = ["PeerConfig", "SomeIpHostPeer", "build_ping_body", "parse_ping_body"]
