<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# Logical service availability protocol

Native data subscription only establishes the ability to exchange samples. It does not establish that the source application is offered. `SendAvailability(index, available)` validates admission, index and direction, locks data_mutex, updates service_available and increments offer_generation only on a change. It clears the acknowledgement token on change, sets state_dirty and queues the index even for unchanged state. Registration is allowed before Start and while disconnected. No native connector is enabled or disabled here.

## Control message format

The 32-byte native AvailabilityControl contains a 16-byte MessageHeader, uint64 token, uint32 operation and uint32 reserved. All reserved fields must be zero. Kind is kServiceState. The operations are:

| Operation | Sender | Meaning |
|---|---|---|
| 0 | Data receiver | Request current state using its receive token |
| 1 | Data receiver | Acknowledge accepted token and generation |
| 2 | Data publisher | Snapshot; event_id 0/1 encodes unavailable/available |

Heartbeat is no longer an AvailabilityControl operation; see [native heartbeat](connection_management.md).

## Synchronization

The receiver generates a nonzero token at initialization and advances it when control or native service connectivity is invalidated. On request with a new token the publisher records peer_token, invalidates its ACK and marks state dirty. The worker sends the current boolean and generation with that token. The receiver rejects wrong tokens, invalid state values and stale generations (unsigned half-range comparison). If a previously available service has a changed generation, it first reports unavailable even if the new snapshot is available, then reports available. This reconstructs the lifecycle after a missed withdrawal. It records accepted generation/token and queues an ACK. A duplicate snapshot does not duplicate the availability callback. The sender accepts ACK for its current peer token and checks generation in Acknowledged().

ACK means transport acceptance, not proof of successful application offer: the callback returns void and GatewayRuntime logs manager errors. A failed native OfferService can therefore leave transport state available while the application skeleton is not offered.

## Bounded work

A preallocated pending ring holds at most one queued index per resource. Updates coalesce to latest state, not historical transitions. Publication revision prevents an old attempt from scheduling a retry over a newer request. Immediate requests precede retry deadlines. Submission failure retries after 10 ms; awaiting reply after 100 ms; maximum retry count is 10. Exhaustion is not a guaranteed delivery mechanism; later state/subscription changes can request new work. Same-token requests do not reset the existing snapshot retry schedule. No publication is attempted while peer_alive is false; heartbeat establishment queues all resources.

## Data admission

Allocate and SendSample require live peer, enabled server, logical available, clean state, matching acknowledgement and native data/control subscriptions. Send additionally verifies the sample generation against current offer_generation. Receiver requires matching accepted token, known available state, matching generation, correct route and valid size. Thus a stale allocated sample cannot be sent as part of a newer logical offer.

[Source](../../src/network/SocomTransport.cpp)

## Availability lifecycle

```mermaid
sequenceDiagram
    autonumber
    participant A as Application owner
    participant P as Publisher transport
    participant W as Control worker
    participant C as Receiver transport
    participant R as Receiver runtime
    A->>P: SendAvailability(true)
    P->>P: Record state and generation; queue index
    C->>W: REQUEST(token)
    W->>P: Publish current state
    P->>C: SNAPSHOT(token,generation,true)
    C->>R: OnAvailability(true)
    C->>P: ACK(token,generation)
    A->>P: Allocate / SendSample after readiness
    P->>C: Data with generation
    A->>P: SendAvailability(false)
    P->>C: SNAPSHOT(token,new generation,false)
    C->>R: OnAvailability(false)
    C->>P: ACK
```

[Editable PlantUML source](availability_lifecycle.puml)


## Control reception and state transitions

The shared control receiver accepts only native event zero and exactly 32 bytes. It rejects zero tokens, unsupported operations, nonzero reserved fields and incorrect header kind. Operations above 2 are rejected. Control messages are matched against the configured resource identity and direction. A request or ACK targets a publisher resource; a snapshot targets a receiver resource.

A new request token invalidates the publisher's ACK and schedules the current state. An ACK is recorded only for the current peer token; the generation comparison in the send predicate prevents an ACK for an older lifecycle from authorizing data. A snapshot is accepted only for the receiver's current token and a live peer. State values other than 0 or 1 are rejected. The unsigned half-range generation comparison rejects stale updates within the serial-number ordering window. An available-to-available transition with changed generation first withdraws the old lifecycle, then offers the current one. The receiver records acceptance and schedules a control response after the callback returns. It does not treat the callback's native offer outcome as an ACK status.

| Receiver state | Trigger | Result |
|---|---|---|
| Unknown | Valid unavailable snapshot | Known unavailable; ACK queued |
| Unknown/unavailable | Valid available snapshot | Availability callback true; ACK queued |
| Available | Duplicate current snapshot | No repeated offer callback; ACK queued |
| Available | Valid unavailable snapshot | Availability callback false; ACK queued |
| Available | Valid available snapshot with changed generation | False then true callback; new generation accepted |
| Any | Wrong token or stale generation | Ignore; no new accepted lifecycle |
| Available | Peer or native connector loss | Invalidate state and report false |

The control worker coalesces updates by resource. A generation represents a logical transition, not an event sequence number. The protocol is intended to synchronize current state rather than deliver every intermediate state as a historical event.
