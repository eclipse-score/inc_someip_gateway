<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# Partial restart and recovery

There are two independent failure boundaries: local SOCom peer loss and remote DDS writer loss. A local application may remain offered while its DDSD is down. Its Gatewayd retains the latest logical state. On heartbeat recovery, the shared control request/snapshot/ACK protocol restores current availability, not historical offers. DDSD receives unavailable callbacks for previously accepted local services on peer loss and publishes Admin Topic withdrawal. Gatewayd withdraws remote skeletons on peer loss; fresh snapshots restore them.

For remote DDSD loss, AdminTopicSubscriber reacts to negative alive-writer count change by sweeping known keys in that domain using a synthetic wall-clock epoch. This is domain-wide, not precise per-writer identification. Registry updates reject older epochs and accept equality; returning writer liveliness alone does not restore availability. A fresh accepted AVAILABLE announcement is needed. The receiving DDSD registers logical state in SOCom; Gatewayd offers the retained GenericSkeleton after accepting the snapshot. Recovery is implemented but this document does not establish timing or successful integration testing.

[Local transport recovery](../../socom_transport/connection_management.md) · [Remote service lifecycle](../../gatewayd/remote_service/README.md) · [Admin Topic](../service_discovery/README.md)

## Remote ddsd restart sequence

```mermaid
sequenceDiagram
    autonumber
    participant A as ECU A DDSD
    participant B as ECU B Admin subscriber
    participant T as ECU B SOCom
    participant G as ECU B Gatewayd
    A->>B: AVAILABLE
    B->>T: Register true
    T->>G: Snapshot true; offer skeleton
    B->>B: Negative liveliness change; sweep domain
    B->>T: Register false
    T->>G: Snapshot false; drain and withdraw
    A->>B: Restart: fresh AVAILABLE
    B->>B: Validate epoch and provider
    B->>T: Register true
    T->>G: Snapshot true; reoffer
```

[Editable PlantUML source](remote_ddsd_restart_sequence.puml)
