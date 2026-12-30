<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# DDSD software design description

DDSD is the DDS-facing daemon. Its runtime coordinates topology, publishing, subscription, explicit discovery and SOCom.


## Component architecture

Logical component view; arrows indicate communication or dependencies, not C++ ownership.

```mermaid
flowchart TD
    subgraph DDSD["DDSD — QM"]
        R["DdsdRuntime"]
        C["Configuration parser"]
        T["TypeRegistry"]
        O["DDS topology"]
        X["SocomTransport"]
        P["DdsPublishService"]
        S["DdsSubscribeService"]
        A["AdminTopicPublisher"]
        B["AdminTopicSubscriber"]
        V["ServiceAvailabilityRegistry"]
        I["DDS abstraction"]
        Y["CycloneDDS adapter"]
        W["WaitSet dispatcher"]
    end
    G["Gatewayd"]
    N["DDS network"]
    G -->|SOCom| X
    R --> C
    R --> T
    R --> O
    R --> X
    R --> P
    R --> S
    R --> A
    R --> B
    X -->|samples| P
    S -->|samples| X
    X -->|local availability| A
    B -->|registry update| V
    B -->|accepted availability| X
    O --> I
    P --> I
    S --> I
    A --> I
    B --> I
    I --> Y
    Y --> W
    Y -->|RTPS| N
```

[Editable PlantUML source](component_view.puml)

## Documentation

- [Concurrency and synchronization](concurrency/README.md)
- [CycloneDDS adapter](cyclonedds_adapter/README.md)
- [Data publishing: SOCom to DDS](data_publishing/README.md)
- [Data subscription: DDS to SOCom](data_subscription/README.md)
- [DDS stack abstraction](dds_abstraction/README.md)
- [Error handling](error_handling/README.md)
- [Partial restart](partial_restart/README.md)
- [Resource and memory management](resource_management/README.md)
- [DDSD runtime and lifecycle](runtime/README.md)
- [Explicit service discovery](service_discovery/README.md)
- [Admin Topic wire format and QoS](service_discovery/admin_topic.md)
- [Availability registry](service_discovery/availability_registry.md)
- [DDS topology](topology/README.md)


## Implementation navigation

These symbols are source navigation aids (including calls made by the component), not additional API guarantees.

- [`src/ddsd/DdsPublishService.cpp`](../../src/ddsd/DdsPublishService.cpp): `DdsPublishService::Create`, `DdsPublishService::OnGatewayMessage`, `DdsPublishService::StopAndDrain`.
- [`src/ddsd/main.cpp`](../../src/ddsd/main.cpp): `DdsdRuntime::Create`.
- [`src/ddsd/DdsdRuntime.cpp`](../../src/ddsd/DdsdRuntime.cpp): `DdsdRuntime::Create`, `SocomTransport::Create`, `DdsPublishService::Create`, `DdsSubscribeService::Create`, `DdsdRuntime::Start`, `DdsdRuntime::StopAndDrain`.
- [`src/ddsd/DdsSubscribeService.cpp`](../../src/ddsd/DdsSubscribeService.cpp): `DdsSubscribeService::DdsSubscribeService`, `DdsSubscribeService::Create`, `DdsSubscribeService::StopAndDrain`.
- [`src/ddsd/admin/AdminTopicSubscriber.cpp`](../../src/ddsd/admin/AdminTopicSubscriber.cpp): `ISocomControl::ResolveService`.
- [`src/ddsd/admin/AdminTopicPublisher.cpp`](../../src/ddsd/admin/AdminTopicPublisher.cpp): `AdminTopicPublisher::AdminTopicPublisher`, `AdminTopicPublisher::NextEpochFor`, `AdminTopicPublisher::PublishAvailability`.
- [`src/ddsd/admin/DdsServiceAvailabilityRegistry.cpp`](../../src/ddsd/admin/DdsServiceAvailabilityRegistry.cpp): `ServiceAvailabilityRegistry::Initialize`, `ServiceAvailabilityRegistry::Update`, `ServiceAvailabilityRegistry::Get`, `ServiceAvailabilityRegistry::Size`.
