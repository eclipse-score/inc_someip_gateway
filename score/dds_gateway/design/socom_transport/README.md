<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# SOCom transport — persistent data plane and shared control plane

The transport bridges the two local processes using SOCom and the gateway IPC binding backed by mw::com. It is not the DDS network protocol. Native connector availability describes the IPC infrastructure, whereas application service availability describes whether a configured application service is offered. Persistent data connectors allow these two lifecycles to be managed independently. Instead, a shared bidirectional control plane synchronizes the latest state and gates data against the accepted lifecycle.

## Component responsibilities

`SocomTransport` implements ISocomControl, IAvailabilitySender, TransportSender and TransportReceiver. `Impl` owns the native runtime, binding client/server, per-service resource table and two shared control connectors (one outgoing server and one incoming client per process). A publisher resource owns a persistent enabled server after Start; a receiver owns a client. Each data connector exposes one native event (0); the actual application event ID is carried in the IPC header. A dedicated native mw::com heartbeat GP/GS pair and polling worker supervise peer progress independently of the SOCom callback path. `ConnectionMonitorLoop` handles lifecycle reconciliation, pending publications and retries. The application discovery callback only records state and requests work; it does not invoke native enable/disable.

```mermaid
flowchart LR
    subgraph G[Gatewayd]
      GP[Local service manager] --> GT[SocomTransport]
      GT --> GS[Outgoing data server]
      GC[Incoming data client] --> GT
      GT --> GR[Remote service manager]
      GT <--> GW[Control worker]
      GT --- GH[Native heartbeat GP/GS and worker]
    end
    subgraph D[DDSD]
      DP[DDS publish service] <-- DC[Incoming data client]
      DS[DDS subscribe service] --> DT[SocomTransport]
      DT --> DD[Outgoing data server]
      DT <--> DW[Control worker]
      DT --- DH[Native heartbeat GP/GS and worker]
      DC --> DT
    end
    GS --> DC
    DD --> GC
    GW <-->|Shared control pair| DW
    GH <-->|Dedicated heartbeat SHM| DH
```

[Editable PlantUML source](component_view.puml)

## Initialization

PrepareStorage creates a stable resource table from both route groups, derives event bounds, creates the runtime, binding and native connectors. Both processes derive names from the local provider ID, service ID and instance ID; the direction selects the interface. The manifest starts `DDSGW6;` and includes ordered key, direction, slot size and subscription count. Internal data service IDs start at 0xC000 plus table index; control IDs are 0xC400 and 0xC401; native heartbeat IDs are 0xC402 and 0xC403. PrepareStorage registers heartbeat deployments and creates/offers the outgoing heartbeat skeleton. Identical ordered configurations and collision-free internal IDs are integration requirements. The code has a TODO for collision-free allocation. Start freezes handlers, opens callback admission, enables the control server and every outgoing data server once, activates binding and starts the heartbeat and connection-monitor workers. Incoming heartbeat proxy creation is deferred until first discovery. A partial failure closes admission and requires owner cleanup.

## Detailed design

- [Logical availability protocol](service_availability.md)
- [Heartbeat and connection management](connection_management.md)
- [Shared-memory sizing and framing](shared_mem_layout.md)
- [Sample transfer and ownership](sample_transfer.md)
- [Concurrency and shutdown](concurrency.md)

[Implementation](../../src/network/SocomTransport.cpp) · [Interface](../../include/network/SocomTransport.h)
