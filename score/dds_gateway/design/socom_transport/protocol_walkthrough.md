<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->



# Understanding the SOCom control protocol

## Why a second plane is needed

The native binding's server connector represents an IPC endpoint. Application offer represents a different fact: whether a source service currently exists. If these facts share one lifecycle, a withdrawal destroys the channel needed to communicate the next state and forces subscription establishment again. The current transport keeps native data providers enabled after startup and exchanges logical availability on a separate shared control event. This also allows state to be registered before the peer exists.

## Independent state variables

| State | Scope | Meaning | Invalidated by |
|---|---|---|---|
| observed session | process | incarnation observed in heartbeat | peer replacement |
| peer_alive | process | fresh heartbeat revision accepted by connection monitor | timeout or replacement |
| peer_subscribed | service | native data subscription | native subscription loss |
| service_available | publisher service | latest local application state | explicit withdrawal |
| offer_generation | publisher service | lifecycle version | increments on boolean change |
| receive_token | receiver service | current synchronization request identity | connection invalidation |
| accepted_token | receiver service | token of accepted snapshot | invalidation |
| ack_token and generation | publisher service | receiver accepted current snapshot | new token or generation |
| state_dirty | publisher service | current state needs publication | successful synchronization path |

A token is not an Admin Topic epoch. A generation is not a process session. They solve different problems and must not be substituted for each other.

## Worked example: offer, withdraw, reoffer

Assume a receiver requests token 7 and a publisher is available at generation 10. The snapshot identifies token 7 and generation 10. Only after the publisher has the matching acknowledgement, clean state, live peer and native subscriptions can it allocate and send. A withdrawal changes the boolean and generation to 11. Reoffer changes generation to 12. Even if the worker coalesces both updates into one available snapshot, the receiver observes a changed generation and can report unavailable followed by available. A sample allocated at generation 10 fails the send generation check. If the receiver restarts, its new token invalidates the previous acceptance even when the publisher remains at generation 12. The numbers illustrate the protocol, not actual initial values.

## Worker scheduling and failure behaviour

The native heartbeat worker checks progress and timeout independently. ConnectionMonitorLoop reconciles lifecycle revisions before service work and revalidates freshness before reopening admission. It consumes immediate pending indices before expired retry timers. A publication revision prevents an old attempt from overwriting the retry schedule of a newer request. The worker does not send service state while peer_alive is false. When a session is established it queues all resources. Retry exhaustion is logged; it is not an eventual-delivery guarantee. A later state or subscription change can trigger another attempt. The heartbeat interval is 100 ms and peer timeout 3000 ms; actual detection latency depends on scheduling and native middleware progress. Lifecycle cleanup can be delayed by application callbacks.

## Callback and lock boundaries

The transport has separate callback and send admission, service-local data and ingress mutexes, a heartbeat mutex and a pending-work mutex. The data mutex protects the publisher's generation and enabled connector; the ingress mutex serializes receiver lifecycle and data handling. The worker may invoke availability callbacks while holding ingress protection. Native receive callbacks may execute under binding locks; Allocate and SendAvailability reject reentrant calls from the data handler. The design must not claim arbitrary callback reentrancy or bounded shutdown latency. Outstanding sample leases survive the Allocate call and are tracked until released, so closing send admission alone is insufficient to free transport storage.

See [availability protocol](service_availability.md), [sample transfer](sample_transfer.md), [concurrency](concurrency.md) and [implementation](../../src/network/SocomTransport.cpp).


### Generation change

```mermaid
sequenceDiagram
    autonumber
    participant A as Application owner
    participant P as Publisher transport
    participant R as Receiver transport
    participant B as Receiver application
    R->>P: Request token 7
    P->>R: Snapshot available generation 10
    R->>B: Available
    R->>P: ACK token 7 generation 10
    A->>P: Withdraw then reoffer
    P->>P: Generation 12 and old ACK invalid
    P->>R: Snapshot available generation 12
    R->>B: Unavailable then available
    R->>P: ACK token 7 generation 12
    A->>P: Attempt send old generation 10
    P->>P: Reject stale sample
```

[Editable PlantUML source](generation_change.puml)
