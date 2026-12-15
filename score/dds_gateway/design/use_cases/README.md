<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->



# End-to-end communication use cases

## Scope and example

Consider ECU A providing service 100, instance 1, event 10 (vehicle speed), and ECU B consuming the same instance. Each ECU runs Gatewayd and DDSD. The provider uses the existing mw::com API; the consumer discovers a local GenericSkeleton offered by Gatewayd B. Both gateways must agree on service/event mapping, datatype and DDS endpoint. The numbers are illustrative, not a tested deployment.

Three independent availability boundaries exist: local mw::com discovery on A, DDS Admin Topic discovery across ECUs, and logical SOCom synchronization on each ECU. A failure at any boundary must not be interpreted as a successful end-to-end offer merely because another boundary remains connected.

## UC-01: Provider already offered before Gatewayd and DDSD start

Gatewayd prepares transport storage and both service managers before registering callbacks. Local service entries and transport indices exist before StartFindService. Remote instances create persistent GenericSkeleton objects without offering them. Discovery may call back synchronously, so local event binding and availability registration must work before transport activation. SendAvailability stores the current boolean, advances generation if changed and queues publication; it does not enable a connector or require a peer. Start then enables persistent providers, activates binding and starts the control and native heartbeat workers. When DDSD becomes reachable, native heartbeat polling establishes fresh session progress; receiver requests its current service state, publisher sends a snapshot, receiver invokes its availability handler and acknowledges. The DDSD handler publishes the Admin Topic. No historical sequence of offers is required.

If the provider withdraws before the peer appears, the retained boolean becomes false. A later request retrieves that current state. If DDSD starts first, the same Gatewayd initialization order applies. A process can finish startup before the application offers or before the peer is reachable. Startup success is not a data-readiness guarantee.

## UC-02: Normal end-to-end event transfer

After Admin Topic reception on B, the subscriber updates the registry, checks the expected provider and resolves the precomputed transport index. DDSD B registers availability with its local transport. Gatewayd B receives a snapshot, offers its persistent skeleton and opens delivery admission on success. A consumer can now discover the local service. Acknowledgement confirms transport acceptance, not native OfferService success.

When A receives a native event, it obtains a writable SOCom sample, serializes into the CDR region and sends it. DDSD A receives a borrowed view and publishes to configured writers. DDSD B takes a serialized sample, obtains a writable transport slot and copies the DDS fragments into it. Gatewayd B validates the transport lifecycle and route, acquires service-local delivery admission, allocates a native skeleton sample, validates and decodes CDR into that sample, then sends it. The consumer obtains a native sample through mw::com. There is no application-level acknowledgement spanning these stages. Failure to acquire a slot or decode a sample drops that sample; service availability is a separate state.

## UC-03: Withdrawal and reoffer

A local withdrawal closes forwarding admission and drains admitted operations before registering false. The transport increments generation and invalidates the previous acknowledgement. An outstanding transport sample from the previous generation cannot be sent as part of the new offer. DDSD publishes unavailable on the Admin Topic when the logical update is accepted. B propagates the state through its own SOCom control protocol; the remote instance closes admission and drains before native StopOfferService. A later offer reuses persistent objects. If intermediate transitions are coalesced, a changed generation can cause the receiver to reconstruct withdrawal before reoffer. This is a current-state protocol, not a lossless history of lifecycle events.

## UC-04: Local peer restart

A lost heartbeat or replaced session invalidates publisher acknowledgement and receiver acceptance state. The receiver advances its token and reports unavailable for previously available services. Gatewayd receives link-down notification; remote services close admission and withdraw. DDSD receives service-level unavailability for services it consumed from Gatewayd and can publish unavailable remotely. On fresh heartbeat the worker schedules synchronization for all resources. The current surviving provider state is retained; only a fresh accepted snapshot restores remote availability. Native data subscriptions and matching acknowledgement must also be present before allocation is permitted.

## UC-05: Remote DDSD restart

If DDSD A crashes, it cannot send a final Admin Topic update. DDSD B detects a negative Admin writer liveliness change and applies a synthetic unavailable update to known keys on that domain. This is domain-wide, not precise per-writer failure detection. The synthetic wall-clock epoch is subject to the same registry comparison as actual samples; it is not guaranteed to exceed every previously received epoch. DDSD A restart recreates its entities and synchronizes current Gatewayd A state. A fresh accepted Admin Topic AVAILABLE on B triggers local SOCom synchronization and native reoffer. Positive liveliness change alone is not sufficient. Recovery requires successful epoch acceptance, control exchange and native offer.

## UC-06: Overload and malformed data

Transport admission can reject data while the peer is absent, subscriptions are missing or a generation is not acknowledged. Native allocation can fail even after admission. The DDS reader has already taken its sample when sink acquisition fails, so this is not a retry queue. A malformed CDR sample must not be sent to a native consumer: the deserializer validates before writing and the allocated native sample is released on error. DDS publication failures on one destination do not prevent attempting the other configured writers.

## Further reading

[Gatewayd runtime](../gatewayd/runtime/README.md), [Remote service](../gatewayd/remote_service/README.md), [DDSD discovery](../ddsd/service_discovery/README.md), [SOCom protocol](../socom_transport/protocol_walkthrough.md).


### Startup before peer

```mermaid
sequenceDiagram
    autonumber
    participant A as Local provider
    participant G as GatewayRuntime
    participant L as LocalServiceManager
    participant T as Gatewayd transport
    participant D as DDSD transport
    participant P as Admin publisher
    G->>T: PrepareStorage
    G->>L: Initialize and register callbacks
    G->>L: StartDiscovery
    L->>A: StartFindService
    A->>L: Existing offer
    L->>L: Bind proxy and subscribe
    L->>T: SendAvailability true before Start
    G->>T: Start persistent connectors
    D->>T: Native heartbeat (poll)
    T->>D: Native heartbeat (poll)
    D->>T: Request current state token
    T->>D: Snapshot token and generation
    D->>P: Availability callback
    D->>T: ACK accepted generation
```

[Editable PlantUML source](startup_before_peer.puml)


### End to end event

```mermaid
sequenceDiagram
    autonumber
    participant A as Provider
    participant G as Gatewayd A
    participant D as DDSD A
    participant E as DDSD B
    participant H as Gatewayd B
    participant B as Consumer
    A->>G: Native event
    G->>G: Allocate transport slot and serialize
    G->>D: SendSample generation and CDR
    D->>E: DDS serialized publication
    E->>E: Take CDR and copy fragments into transport slot
    E->>H: SendSample generation and CDR
    H->>H: Validate admission and allocate native sample
    H->>H: Validate CDR and deserialize
    H->>B: GenericSkeleton Send
```

[Editable PlantUML source](end_to_end_event.puml)


### Remote restart

```mermaid
sequenceDiagram
    autonumber
    participant G as Gatewayd A
    participant D as DDSD A
    participant E as DDSD B
    participant H as Gatewayd B
    participant B as Consumer
    E->>E: Detect negative Admin writer liveliness change
    E->>E: Apply synthetic unavailable epoch if accepted
    E->>H: Synchronize unavailable snapshot
    H->>H: Close admission and drain
    H->>B: StopOfferService
    D->>G: Restart and exchange heartbeats
    D->>G: Request current state
    G->>D: Current available snapshot
    D->>E: Fresh Admin AVAILABLE
    E->>H: Synchronize available snapshot
    H->>B: OfferService if successful
```

[Editable PlantUML source](remote_restart.puml)
