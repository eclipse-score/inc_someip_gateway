<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# Data publishing: SOCom to DDS

`DdsPublishService::Create` builds writer routes from local provider, service key and event ID. Each configured destination domain gets a writer when creation succeeds. Missing topics/domains or failed writer creation are skipped, so partial fanout is possible. `OnGatewayMessage` looks up the matching route and forwards the already serialized payload to its writers directly. No asynchronous publishing queue is implied by this path.

## Implementation references

- [`src/ddsd/DdsPublishService.cpp`](../../../src/ddsd/DdsPublishService.cpp)
- [`src/ddsd/adapter/cyclonedds/CycloneDdsDataWriter.cpp`](../../../src/ddsd/adapter/cyclonedds/CycloneDdsDataWriter.cpp)
- [`src/ddsd/DdsdRuntime.cpp`](../../../src/ddsd/DdsdRuntime.cpp)

## Use case: one event forwarded to multiple DDS domains
A configured event is identified by provider, service, instance and event. During creation, the service builds a writer route and attempts to create a writer for each destination domain. At runtime `OnGatewayMessage` enters callback admission, rejects null payloads or fewer than four bytes, then scans routes for matching ProviderKey and EventId. Each non-null writer is called synchronously with the same borrowed serialized buffer. No per-domain application payload conversion is performed here. The SOCom receive callback retains ownership of its shared-memory view for the duration of this call only.

A write failure is logged and does not prevent the next writer from being attempted. The function returns void; there is no success acknowledgement to the original sender. An unmatched route produces no write. The writer adapter serializes its own write operations with a mutex. The route list is prepared before runtime processing; callback admission is closed during shutdown.

Example: event 7 of service 100, instance 1, configured on domains 0 and 1, selects two writers. A failure on domain 0 does not suppress the attempt on domain 1. This example illustrates route selection, not a tested deployment.

### Multi domain publish sequence

```mermaid
sequenceDiagram
    autonumber
    participant C as SOCom client callback
    participant S as SocomTransport
    participant P as DdsPublishService
    participant W0 as CycloneDdsDataWriter (domain 0)
    participant W1 as CycloneDdsDataWriter (domain 1)
    participant D as CycloneDDS
    C->>S: OnDdsDataIpc(provider, service, event, payload)
    S->>P: OnGatewayMessage(...)
    P->>P: CallbackAdmission, check payload >= 4 bytes
    alt admitted and valid payload
    P->>P: match ProviderKey and EventId
    P->>W0: write_cdr(payload, size)
    W0->>W0: lock writer mutex
    W0->>D: ddsi_serdata_from_ser_iov(...)
    W0->>D: dds_writecdr(...)
    W0-->>P: DdsStatus
    opt failure
    P->>P: log error
    end
    P->>W1: write_cdr(same payload, size)
    W1->>D: construct serdata and write
    W1-->>P: DdsStatus
    else rejected
    P->>P: return without publication
    end
    P-->>S: return
    S-->>C: borrowed payload lifetime ends
```

[Editable PlantUML source](multi_domain_publish_sequence.puml)

### Class view

```mermaid
classDiagram
    direction TB
    class DdsPublishService {
        Create()
        OnGatewayMessage()
        StopAndDrain()
        ~DdsPublishService()
        DdsPublishService()
        DdsPublishService()
        callback_drain_
        routes_
    }
    class WriterRoute {
    }
```

[Editable PlantUML source](class_view.puml)

## Interface declaration references

The class view is derived from the supplied header declarations. Method names are shown without full signatures; consult the declarations for parameter types, access qualifiers and overloads. Ownership edges are shown for detected smart-pointer members; borrowed references are explained in the behavioural sections.

- [ddsd/DdsPublishService.h](../../../include/ddsd/DdsPublishService.h)


## Implementation navigation

These symbols are source navigation aids (including calls made by the component), not additional API guarantees.

- [`src/ddsd/DdsPublishService.cpp`](../../../src/ddsd/DdsPublishService.cpp): `DdsPublishService::Create`, `DdsPublishService::OnGatewayMessage`, `DdsPublishService::StopAndDrain`.
