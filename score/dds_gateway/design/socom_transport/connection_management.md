<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# Heartbeat and connection management

Process liveness is independent of logical application availability. Each process publishes and polls a dedicated native mw::com heartbeat event, bypassing SOCom data and availability connectors. The heartbeat worker does not register a receive handler. This separates steady-state heartbeat processing from asynchronous application callbacks; it does not establish a hard real-time bound or prove independence from all middleware locks.

## Native deployment and lifetime

| Service instance specifier | Service ID | Provider (GS) | Consumer (GP) |
|---|---|---|---|
| `bridged_dds_gw_heartbeat_g2d` | `0xC402` | Gatewayd | DDSD |
| `bridged_dds_gw_heartbeat_d2g` | `0xC403` | DDSD | Gatewayd |

Both deployments use instance ID 1, version 1.0, SHM, QM, event `Heartbeat` (ID 1), four provider sample slots and one subscriber. `RegisterHeartbeatDeployment` registers both configurations programmatically in the existing mw::com runtime. No additional integrator JSON is required; internal IDs must not collide with other deployments.

`PrepareHeartbeat` creates and offers the outgoing GenericSkeleton during `PrepareStorage`. `RunHeartbeat` calls `TryBindHeartbeat` until the incoming service is discovered, then creates the GenericProxy and subscribes with capacity one. The proxy is retained across peer loss and recovery; automatic middleware reconnection is relied upon. Initial discovery and proxy creation can occur after Start and may allocate. Recovery across abrupt provider restart must be validated on the target middleware.

## Polling and lifecycle

The native 16-byte payload contains a nonzero uint64 process session and uint64 sequence. The worker polls at most one sample per iteration and publishes every 100 ms, incrementing the sequence on successful Send. The first sample establishes a baseline; a subsequent increasing sequence for the same session establishes freshness. A duplicate does not refresh the timeout. A session change or 3000 ms without fresh progress closes peer admission and invalidates the heartbeat revision. These timings are nominal; scheduling, discovery and native calls can delay processing.

`ConnectionMonitorLoop` consumes the session, freshness and revision under `heartbeat_mutex`. On loss or replacement it clears publisher peer/ack tokens, marks state dirty, clears receiver acceptance, advances receive tokens and reports previously available services unavailable. Gatewayd additionally receives link-down notification; DDSD uses per-service callbacks to publish Admin Topic withdrawals. Before reopening admission the monitor revalidates the session, revision and freshness. It then reports Gatewayd link-up and queues current-state synchronization. Only accepted availability snapshots restore remote offers. Already admitted operations may finish.

Native control subscription changes still invalidate synchronization tokens. Native data loss clears receive state; native data availability subscribes event 0 and requests synchronization. Neither substitutes for heartbeat progress. Shutdown stops and joins the heartbeat worker and connection monitor before destroying native objects. Heartbeat indicates process progress, not the health of every data or availability callback. Timing policy configuration and target restart/concurrency validation remain open.

[Source](../../src/network/SocomTransport.cpp)

## Heartbeat recovery

```mermaid
sequenceDiagram
    autonumber
    participant P as Peer native GS
    participant H as Heartbeat polling worker
    participant W as Connection monitor
    participant T as Service resources
    P->>H: Session A, increasing sequence (poll)
    H->>W: Fresh revision
    W->>T: Validate revision, open admission, queue sync
    Note over P,H: New session or timeout
    H->>H: Close peer admission, invalidate revision
    H->>W: Lifecycle change
    W->>T: Invalidate tokens, report unavailable
    P->>H: Fresh sequence progress (poll)
    H->>W: Fresh revision
    W->>W: Revalidate after cleanup
    W->>T: Open admission, queue current state sync
```

[Editable PlantUML source](heartbeat_recovery.puml)
