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

"""Host-side SOME/IP + SD peer for the event_exchange integration test.

Runs on the test host alongside the guest (DUT) and drives both directions
of the feature integration test over real SOME/IP+SD on a tap interface.
Packet codecs are shared with the TC8 helpers; the peer-specific state
machine and payload oracle remain local to this test.
"""

import ipaddress
import queue
import logging
import socket
import struct
import threading
import time
from dataclasses import dataclass
from typing import List, Optional, Sequence

from helpers.someip_types import (
    IPv4EndpointOption,
    L4Protocols,
    SOMEIPHeader,
    SOMEIPMessageType,
    SOMEIPReturnCode,
    SOMEIPSDEntry,
    SOMEIPSDEntryType,
    SOMEIPSDHeader,
)

_log = logging.getLogger(__name__)

SD_MULTICAST_ADDR = "224.244.224.245"
SD_PORT = 30490
SD_SERVICE_ID = 0xFFFF
SD_METHOD_ID = 0x8100
SD_SUBSCRIBE = int(SOMEIPSDEntryType.Subscribe)
SD_SUBSCRIBE_ACK = int(SOMEIPSDEntryType.SubscribeAck)
UDP_PROTOCOL = int(L4Protocols.UDP)


# -----------------------------------------------------------------------------
# PingBody: layout must match tests/integration_test/event_exchange/service_interface.h
# -----------------------------------------------------------------------------

PAYLOAD_MARKER: int = 0x45584348_1700B1D6
PING_BODY_SIZE: int = 64
_PING_BODY_FIXED_LEN: int = 16  # marker + counter, little-endian


def build_ping_body(counter: int) -> bytes:
    """Mirror make_body(counter) from the C++ service_interface.h header."""
    marker_counter = struct.pack("<QQ", PAYLOAD_MARKER, counter)
    padding = bytes((counter + i) & 0xFF for i in range(PING_BODY_SIZE - _PING_BODY_FIXED_LEN))
    body = marker_counter + padding
    assert len(body) == PING_BODY_SIZE
    return body


def parse_ping_body(payload: bytes, expected_counter: int) -> Optional[int]:
    """Return expected_counter iff *payload* matches that exact sequence body.

    Comparing against the receiver's expected counter prevents a coherent
    rewrite to a different, otherwise valid PingBody from passing.
    """
    if len(payload) != PING_BODY_SIZE:
        return None
    marker, counter = struct.unpack_from("<QQ", payload, 0)
    if marker != PAYLOAD_MARKER:
        return None
    if counter != expected_counter:
        return None
    if payload != build_ping_body(expected_counter):
        return None
    return expected_counter


# -----------------------------------------------------------------------------
# Minimal SOME/IP + SD encoding for this test
# -----------------------------------------------------------------------------


@dataclass(frozen=True)
class _SdEntry:
    entry_type: int
    service_id: int
    instance_id: int
    major_version: int
    ttl: int
    eventgroup_id: int = 0
    eventgroup_counter: int = 0
    options: tuple[tuple[str, int, int], ...] = ()


def _parse_someip(packet: bytes, expected_interface_version: Optional[int] = None) -> tuple[int, int, int, bytes]:
    """Parse one SOME/IP packet through the shared TC8 codec."""
    header, remaining = SOMEIPHeader.parse(packet)
    if remaining:
        raise ValueError("multiple SOME/IP messages in one UDP datagram are unsupported")
    if header.return_code != SOMEIPReturnCode.E_OK:
        raise ValueError(f"unexpected SOME/IP return_code=0x{int(header.return_code):02x}")
    if expected_interface_version is not None and header.interface_version != expected_interface_version:
        raise ValueError(
            f"unexpected SOME/IP interface_version={header.interface_version} "
            f"(expected {expected_interface_version})"
        )
    return header.service_id, header.method_id, int(header.message_type), header.payload


def _build_someip_notification(
    service_id: int,
    method_id: int,
    payload: bytes,
    session_id: int,
    interface_version: int,
) -> bytes:
    """Build a NOTIFICATION packet via the shared TC8 SOME/IP codec."""
    return SOMEIPHeader(
        service_id=service_id,
        method_id=method_id,
        client_id=0,
        session_id=session_id & 0xFFFF or 1,
        interface_version=interface_version,
        message_type=SOMEIPMessageType.NOTIFICATION,
        return_code=SOMEIPReturnCode.E_OK,
        payload=payload,
    ).build()


def _udp_endpoint_option(address: str, port: int) -> IPv4EndpointOption:
    return IPv4EndpointOption(
        address=ipaddress.IPv4Address(address),
        l4proto=L4Protocols.UDP,
        port=port,
    )


def _parse_sd_datagram(packet: bytes) -> list[_SdEntry]:
    try:
        header, remaining = SOMEIPHeader.parse(packet)
        if remaining:
            return []
        if (
            header.service_id != SD_SERVICE_ID
            or header.method_id != SD_METHOD_ID
            or header.interface_version != 1
            or header.message_type != SOMEIPMessageType.NOTIFICATION
            or header.return_code != SOMEIPReturnCode.E_OK
        ):
            return []

        sd_header, sd_remaining = SOMEIPSDHeader.parse(header.payload)
        if sd_remaining:
            return []
        sd_header = sd_header.resolve_options()

        result = []
        for entry in sd_header.entries:
            endpoints = tuple(
                (str(option.address), int(option.l4proto), option.port)
                for option in entry.options
                if isinstance(option, IPv4EndpointOption)
            )
            result.append(
                _SdEntry(
                    int(entry.sd_type),
                    entry.service_id,
                    entry.instance_id,
                    entry.major_version,
                    entry.ttl,
                    entry.eventgroup_id
                    if entry.sd_type in (SOMEIPSDEntryType.Subscribe, SOMEIPSDEntryType.SubscribeAck)
                    else 0,
                    entry.eventgroup_counter
                    if entry.sd_type in (SOMEIPSDEntryType.Subscribe, SOMEIPSDEntryType.SubscribeAck)
                    else 0,
                    endpoints,
                )
            )
        return result
    except (OSError, struct.error, ValueError):
        return []


def _sd_entry(
    sd_type: SOMEIPSDEntryType,
    service_id: int,
    instance_id: int,
    major_version: int,
    ttl: int,
    eventgroup_id: int = 0,
    eventgroup_counter: int = 0,
    endpoint: Optional[IPv4EndpointOption] = None,
) -> SOMEIPSDEntry:
    """Construct an SOME/IP-SD entry via the TC8 dataclass.

    For Subscribe/SubscribeAck ``minver_or_counter`` encodes the counter nibble
    and the eventgroup id. For OfferService it is the minor version (0).
    """
    if sd_type in (SOMEIPSDEntryType.Subscribe, SOMEIPSDEntryType.SubscribeAck):
        minver_or_counter = ((eventgroup_counter & 0x0F) << 16) | (eventgroup_id & 0xFFFF)
    else:
        minver_or_counter = 0
    options: Sequence[IPv4EndpointOption] = (endpoint,) if endpoint is not None else ()
    return SOMEIPSDEntry(
        sd_type=sd_type,
        service_id=service_id,
        instance_id=instance_id,
        major_version=major_version,
        ttl=ttl,
        minver_or_counter=minver_or_counter,
        options_1=tuple(options),
    )


def _multicast_socket(local_ip: str) -> socket.socket:
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM, socket.IPPROTO_UDP)
    sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    sock.bind(("", SD_PORT))
    sock.setsockopt(
        socket.IPPROTO_IP,
        socket.IP_ADD_MEMBERSHIP,
        struct.pack("4s4s", socket.inet_aton(SD_MULTICAST_ADDR), socket.inet_aton(local_ip)),
    )
    return sock


def _unicast_sd_socket(local_ip: str) -> socket.socket:
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM, socket.IPPROTO_UDP)
    sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    sock.setsockopt(socket.IPPROTO_IP, socket.IP_MULTICAST_IF, socket.inet_aton(local_ip))
    sock.setsockopt(socket.IPPROTO_IP, socket.IP_MULTICAST_LOOP, 1)
    sock.bind((local_ip, SD_PORT))
    return sock


# -----------------------------------------------------------------------------
# Host peer
# -----------------------------------------------------------------------------


SD_TTL_SECONDS = 120


@dataclass
class PeerConfig:
    host_ip: str
    dut_ip: str
    major_version: int = 1
    # DUT offers tx_service; peer subscribes and asserts received samples.
    tx_service_id: int = 0x1234
    tx_instance_id: int = 0x0001
    tx_eventgroup_id: int = 0x8001
    tx_event_id: int = 0x8001
    tx_expected_samples: int = 10
    tx_collect_timeout_s: float = 60.0
    # Peer offers rx_service; DUT subscribes and the peer sends notifications.
    rx_service_id: int = 0x1235
    rx_instance_id: int = 0x0001
    rx_eventgroup_id: int = 0x8002
    rx_event_id: int = 0x8002
    rx_notification_count: int = 10
    rx_notification_interval_s: float = 0.05
    # SD cadence, timeouts, and listening ports.
    offer_cycle_s: float = 1.0
    subscribe_retry_s: float = 1.0
    sd_timeout_s: float = 30.0
    rx_notification_port: int = 31334
    tx_notification_port: int = 31335


class SomeIpHostPeer:
    """Context-managed bidirectional SOME/IP+SD peer.

    The SD dispatch thread routes unicast acknowledgements and subscriptions.
    ``dut_to_host`` subscribes to the DUT offer and collects notifications;
    ``host_to_dut`` offers the host service, acknowledges the DUT subscription,
    and sends notifications only after ``release_rx_notifications()``.
    """

    def __init__(self, cfg: PeerConfig):
        self._cfg = cfg
        self._stop = threading.Event()
        self._threads: List[threading.Thread] = []
        self._session_id = 0
        self._session_lock = threading.Lock()
        self._errors_lock = threading.Lock()
        self._subscribe_acks: queue.Queue[_SdEntry] = queue.Queue()
        self._subscriptions: queue.Queue[_SdEntry] = queue.Queue()
        self._subscribe_ack_event = threading.Event()
        self._rx_subscribed_event = threading.Event()
        self._tx_done_event = threading.Event()
        self._start_rx_notifications = threading.Event()

        # Sockets (owned by the threads; closed in stop()).
        self._sd_mcast_sock: Optional[socket.socket] = None  # recv SD on multicast
        self._sd_unicast_sock: Optional[socket.socket] = None  # send/recv SD unicast
        self._rx_notif_sock: Optional[socket.socket] = None  # recv NOTIFs for DUT->host
        self._tx_notif_sock: Optional[socket.socket] = None  # send NOTIFs for host->DUT

        # Observations exposed to the test.
        self.dut_to_host_subscribed: bool = False
        self.dut_to_host_subscribe_ack: bool = False
        self.dut_to_host_valid_samples: List[int] = []
        self.host_to_dut_subscribed: bool = False
        self.host_to_dut_sent: int = 0
        self.errors: List[str] = []

    def _record_error(self, message: str) -> None:
        with self._errors_lock:
            self.errors.append(message)

    # ---------------------------------------------------------------- lifecycle

    def __enter__(self) -> "SomeIpHostPeer":
        self.start()
        return self

    def __exit__(self, exc_type, exc, tb) -> None:
        self.stop()

    def start(self) -> None:
        self._stop.clear()
        try:
            self._sd_mcast_sock = _multicast_socket(self._cfg.host_ip)
            self._sd_mcast_sock.settimeout(0.5)
            self._sd_unicast_sock = _unicast_sd_socket(self._cfg.host_ip)
            self._sd_unicast_sock.settimeout(0.5)

            self._rx_notif_sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
            self._rx_notif_sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
            self._rx_notif_sock.bind((self._cfg.host_ip, self._cfg.rx_notification_port))
            self._rx_notif_sock.settimeout(0.5)

            self._tx_notif_sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
            self._tx_notif_sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
            self._tx_notif_sock.bind((self._cfg.host_ip, self._cfg.tx_notification_port))

            self._threads = [
                threading.Thread(target=self._sd_dispatch_loop, daemon=True),
                threading.Thread(target=self._dut_to_host_loop, daemon=True),
                threading.Thread(target=self._host_to_dut_loop, daemon=True),
            ]
            for t in self._threads:
                t.start()
        except BaseException:
            self.stop()
            raise

    def stop(self) -> None:
        self._stop.set()
        self._start_rx_notifications.set()
        threads = self._threads
        self._threads = []
        for t in threads:
            if t.ident is not None:
                t.join(timeout=5.0)
        for attr in ("_sd_mcast_sock", "_sd_unicast_sock", "_rx_notif_sock", "_tx_notif_sock"):
            sock = getattr(self, attr)
            setattr(self, attr, None)
            if sock is not None:
                try:
                    sock.close()
                except OSError:
                    pass
        with self._errors_lock:
            errors_snapshot = list(self.errors)
        for note in errors_snapshot:
            _log.warning("peer error: %s", note)

    def _next_session_id(self) -> int:
        with self._session_lock:
            self._session_id = self._session_id % 0xFFFF + 1
            return self._session_id

    def _build_sd_packet(self, entry: SOMEIPSDEntry) -> bytes:
        """Wrap a single SD entry into a SOME/IP-SD NOTIFICATION datagram
        using the shared TC8 codec. ``assign_option_indexes`` deduplicates
        the entry's options into the header-level options array."""
        sd_header = SOMEIPSDHeader(entries=(entry,)).assign_option_indexes()
        return SOMEIPHeader(
            service_id=SD_SERVICE_ID,
            method_id=SD_METHOD_ID,
            client_id=0,
            session_id=self._next_session_id(),
            interface_version=1,
            message_type=SOMEIPMessageType.NOTIFICATION,
            return_code=SOMEIPReturnCode.E_OK,
            payload=sd_header.build(),
        ).build()

    def _sd_dispatch_loop(self) -> None:
        while not self._stop.is_set():
            try:
                packet, _ = self._sd_unicast_sock.recvfrom(65535)
            except socket.timeout:
                continue
            except OSError:
                return
            for entry in _parse_sd_datagram(packet):
                if (
                    entry.entry_type == SOMEIPSDEntryType.SubscribeAck
                    and entry.service_id == self._cfg.tx_service_id
                    and entry.instance_id == self._cfg.tx_instance_id
                ):
                    self._subscribe_acks.put(entry)
                elif (
                    entry.entry_type == SOMEIPSDEntryType.Subscribe
                    and entry.service_id == self._cfg.rx_service_id
                    and entry.instance_id == self._cfg.rx_instance_id
                ):
                    self._subscriptions.put(entry)

    # ------------------------------------------------------------- DUT -> host

    def _send_tx_subscribe(self) -> None:
        entry = _sd_entry(
            SOMEIPSDEntryType.Subscribe,
            self._cfg.tx_service_id,
            self._cfg.tx_instance_id,
            self._cfg.major_version,
            SD_TTL_SECONDS,
            eventgroup_id=self._cfg.tx_eventgroup_id,
            endpoint=_udp_endpoint_option(self._cfg.host_ip, self._cfg.rx_notification_port),
        )
        self._sd_unicast_sock.sendto(
            self._build_sd_packet(entry), (self._cfg.dut_ip, SD_PORT)
        )

    def _dut_to_host_loop(self) -> None:
        try:
            dut_endpoint = self._await_dut_offer()
            if dut_endpoint is None:
                self._record_error("no DUT OfferService within deadline")
                return
            dut_ip, dut_port = dut_endpoint
            _log.info("peer: DUT TX offer at %s:%d, subscribing", dut_ip, dut_port)

            subscribe_deadline = time.monotonic() + self._cfg.sd_timeout_s
            while not self._stop.is_set():
                remaining = subscribe_deadline - time.monotonic()
                if remaining <= 0:
                    break
                self._send_tx_subscribe()
                self.dut_to_host_subscribed = True
                if self._await_subscribe_ack(timeout_s=min(self._cfg.subscribe_retry_s, remaining)):
                    self.dut_to_host_subscribe_ack = True
                    break

            if not self.dut_to_host_subscribe_ack:
                self._record_error("no SubscribeAck from DUT within deadline")
                return
            self._collect_dut_notifications()
        except Exception as exc:  # pragma: no cover - diagnostic only
            self._record_error(f"dut_to_host_loop crashed: {exc}")
        finally:
            self._tx_done_event.set()

    def _await_dut_offer(self) -> Optional[tuple]:
        """Capture SD datagrams until an OfferService for the DUT's TX service arrives."""
        deadline = time.monotonic() + self._cfg.sd_timeout_s
        while not self._stop.is_set() and time.monotonic() < deadline:
            try:
                data, _ = self._sd_mcast_sock.recvfrom(65535)
            except socket.timeout:
                continue
            for offer in _parse_sd_datagram(data):
                if (
                    offer.entry_type == SOMEIPSDEntryType.OfferService
                    and offer.service_id == self._cfg.tx_service_id
                    and offer.instance_id == self._cfg.tx_instance_id
                    and offer.major_version == self._cfg.major_version
                    and offer.ttl > 0
                ):
                    for address, protocol, port in offer.options:
                        if protocol == UDP_PROTOCOL:
                            return address, port
        return None

    def _await_subscribe_ack(self, timeout_s: float = 5.0) -> bool:
        deadline = time.monotonic() + timeout_s
        while not self._stop.is_set():
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                break
            try:
                entry = self._subscribe_acks.get(timeout=min(0.5, remaining))
            except queue.Empty:
                continue
            if (
                entry.eventgroup_id == self._cfg.tx_eventgroup_id
                and entry.major_version == self._cfg.major_version
                and entry.ttl > 0
            ):
                self._subscribe_ack_event.set()
                return True
        return False

    def wait_for_subscribe_ack(self, timeout_s: float) -> bool:
        """Wait until the DUT acknowledges the host's TX event subscription."""
        return self._subscribe_ack_event.wait(timeout_s)

    def wait_for_rx_subscription(self, timeout_s: float) -> bool:
        """Wait until the DUT subscribes to the host's RX service and receives SubscribeAck."""
        return self._rx_subscribed_event.wait(timeout_s)

    def wait_for_tx_samples(self, timeout_s: float) -> bool:
        """Wait until the peer finishes collecting expected TX samples or stops on error."""
        return self._tx_done_event.wait(timeout_s)

    def release_rx_notifications(self) -> None:
        """Allow host-to-DUT notifications after the guest app is ready."""
        self._start_rx_notifications.set()

    def _collect_dut_notifications(self) -> None:
        try:
            deadline = time.monotonic() + self._cfg.tx_collect_timeout_s
            next_expected_counter = 0
            while (
                not self._stop.is_set()
                and time.monotonic() < deadline
                and len(self.dut_to_host_valid_samples) < self._cfg.tx_expected_samples
            ):
                try:
                    data, _ = self._rx_notif_sock.recvfrom(65535)
                except socket.timeout:
                    continue
                except OSError as exc:
                    if not self._stop.is_set():
                        self._record_error(f"TX notification recv failed: {exc}")
                    return
                try:
                    header, remaining = SOMEIPHeader.parse(data)
                except ValueError as exc:
                    self._record_error(f"invalid TX SOME/IP notification frame: {exc}")
                    return
                if remaining:
                    self._record_error(
                        f"TX notification datagram has {len(remaining)} unparsed trailing bytes"
                    )
                    return
                service_id = header.service_id
                method_id = header.method_id
                message_type = int(header.message_type)
                interface_version = header.interface_version
                return_code = int(header.return_code)
                payload = header.payload
                if (
                    service_id != self._cfg.tx_service_id
                    or method_id != self._cfg.tx_event_id
                    or header.message_type != SOMEIPMessageType.NOTIFICATION
                    or interface_version != self._cfg.major_version
                    or header.return_code != SOMEIPReturnCode.E_OK
                ):
                    self._record_error(
                        "unexpected TX notification header: "
                        f"service=0x{service_id:04x} method=0x{method_id:04x} "
                        f"type=0x{message_type:02x} iface_ver={interface_version} "
                        f"return_code=0x{return_code:02x}"
                    )
                    return
                counter = parse_ping_body(payload, next_expected_counter)
                if counter is None:
                    self._record_error(
                        f"corrupted or out-of-sequence TX payload for expected counter "
                        f"{next_expected_counter} (len={len(payload)})"
                    )
                    return
                self.dut_to_host_valid_samples.append(counter)
                next_expected_counter += 1

            if not self._stop.is_set() and len(self.dut_to_host_valid_samples) < self._cfg.tx_expected_samples:
                self._record_error(
                    f"only collected {len(self.dut_to_host_valid_samples)}/"
                    f"{self._cfg.tx_expected_samples} DUT notifications before deadline"
                )
        finally:
            self._tx_done_event.set()

    # ------------------------------------------------------------- host -> DUT

    def _host_to_dut_loop(self) -> None:
        try:
            dut_subscriber = self._offer_until_dut_subscribes()
            if dut_subscriber is None:
                self._record_error("DUT never subscribed to host RX service")
                return
            self.host_to_dut_subscribed = True
            subscriber_ip, subscriber_port, eventgroup_counter = dut_subscriber
            self._send_subscribe_ack(eventgroup_counter)
            self._rx_subscribed_event.set()
            self._start_rx_notifications.wait()
            if self._stop.is_set():
                return
            self._send_notifications_to_dut((subscriber_ip, subscriber_port))
        except Exception as exc:  # pragma: no cover - diagnostic only
            self._record_error(f"host_to_dut_loop crashed: {exc}")

    def _send_offer(self) -> None:
        entry = _sd_entry(
            SOMEIPSDEntryType.OfferService,
            self._cfg.rx_service_id,
            self._cfg.rx_instance_id,
            self._cfg.major_version,
            SD_TTL_SECONDS,
            endpoint=_udp_endpoint_option(self._cfg.host_ip, self._cfg.tx_notification_port),
        )
        self._sd_unicast_sock.sendto(
            self._build_sd_packet(entry), (SD_MULTICAST_ADDR, SD_PORT)
        )

    def _offer_until_dut_subscribes(self) -> Optional[tuple[str, int, int]]:
        """Send OfferService on multicast every ``offer_cycle_s`` until the
        DUT replies with SubscribeEventgroup on our unicast SD socket."""
        deadline = time.monotonic() + self._cfg.sd_timeout_s
        next_offer = 0.0
        while not self._stop.is_set():
            now = time.monotonic()
            remaining = deadline - now
            if remaining <= 0:
                break
            if now >= next_offer:
                self._send_offer()
                next_offer = now + self._cfg.offer_cycle_s
                remaining = deadline - time.monotonic()
                if remaining <= 0:
                    break

            try:
                entry = self._subscriptions.get(timeout=min(0.5, remaining))
            except queue.Empty:
                continue
            if (
                entry.eventgroup_id != self._cfg.rx_eventgroup_id
                or entry.major_version != self._cfg.major_version
                or entry.ttl == 0
            ):
                continue
            for address, protocol, port in entry.options:
                if protocol == UDP_PROTOCOL:
                    return address, port, entry.eventgroup_counter
        return None

    def _send_subscribe_ack(self, eventgroup_counter: int) -> None:
        entry = _sd_entry(
            SOMEIPSDEntryType.SubscribeAck,
            self._cfg.rx_service_id,
            self._cfg.rx_instance_id,
            self._cfg.major_version,
            SD_TTL_SECONDS,
            eventgroup_id=self._cfg.rx_eventgroup_id,
            eventgroup_counter=eventgroup_counter,
        )
        self._sd_unicast_sock.sendto(
            self._build_sd_packet(entry), (self._cfg.dut_ip, SD_PORT)
        )

    def _send_notifications_to_dut(self, subscriber: tuple) -> None:
        subscriber_ip, subscriber_port = subscriber
        for i in range(self._cfg.rx_notification_count):
            if self._stop.is_set():
                return
            payload = build_ping_body(i)
            notification = _build_someip_notification(
                service_id=self._cfg.rx_service_id,
                method_id=self._cfg.rx_event_id,
                payload=payload,
                session_id=i + 1,
                interface_version=self._cfg.major_version,
            )
            self._tx_notif_sock.sendto(notification, (subscriber_ip, subscriber_port))
            self.host_to_dut_sent += 1
            time.sleep(self._cfg.rx_notification_interval_s)


__all__ = ["PeerConfig", "SomeIpHostPeer", "build_ping_body", "parse_ping_body"]
