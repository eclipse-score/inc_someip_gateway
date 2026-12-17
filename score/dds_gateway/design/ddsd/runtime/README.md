<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# DDSD runtime and lifecycle

## Construction
`DdsdRuntime::Create` takes ownership of the DDS stack, builds the type registry, domains and topics, optionally creates Admin Topics, constructs SOCom transport and calls `PrepareStorage`, including native heartbeat deployment registration and outgoing skeleton offer. It then creates the admin publisher, registers availability and data handlers, constructs publish and subscribe services and registers Admin Topic callbacks for receive domains. Errors in these construction stages are returned to the caller.

## Startup and shutdown
`Start` changes the lifecycle from prepared to starting under the lifecycle mutex. Transport starts its heartbeat and connection-monitor workers before DDS dispatch. If dispatch startup fails, dispatch is stopped and drained before transport ingress is stopped. The final state is running or failed. `StopAndDrain` waits for concurrent startup/shutdown transitions, stops DDS dispatch, closes SOCom ingress, drains admin and application callbacks before releasing dependent resources. The destructor terminates if draining fails; it cannot safely destroy callback targets in that case.

## Implementation references

- [`src/ddsd/DdsdRuntime.cpp`](../../../src/ddsd/DdsdRuntime.cpp)

## Initialization contract and ownership
The caller supplies a parsed configuration, a unique DDS stack and configuration-derived capacity. `Create` transfers stack ownership to the runtime. The type registry is built first because both DDS topics and transport sizing depend on compiled types. Domain and topic maps outlive their dependent readers and writers. Admin entities are conditional on explicit discovery being enabled. Transport preparation precedes service-index resolution. The availability callback captures the admin publisher and the data callback captures the publication service; neither capture owns its target. The runtime must therefore drain callbacks before destroying those targets.

| Stage | Result | Failure behaviour |
|---|---|---|
| BuildTypeRegistry | Compiled types and updated capacity | Return error |
| BuildDomains / BuildTopics | Domain and topic maps | Return error |
| admin::CreateAll | Admin contexts | Return error |
| SocomTransport::Create / PrepareStorage | Resource table and connectors | Return error |
| DdsPublishService::Create | Writer routes | Return error if creation reports failure; individual writer failures may be skipped |
| DdsSubscribeService::Create | Readers and sink contexts | Return error |
| subscribe_admin_topic | Admin callback contexts | Return error |

## Lifecycle and shutdown
The lifecycle mutex serializes state transitions, not the complete startup operation. Start is idempotent in Running; other states except Prepared reject it. Stop waits on the condition variable until neither Starting nor Stopping is active. Shutdown stops dispatch workers, closes transport ingress, drains admin readers, drains application readers, drains publication callbacks and finally releases transport resources. A failed drain leaves the lifecycle Failed and dependent resources alive; destruction terminates rather than returning with live callbacks. This ordering protects borrowed sink and callback pointers.

### Initialization sequence

```mermaid
sequenceDiagram
    autonumber
    actor Main as Main
    participant R as DdsdRuntime
    participant T as TypeRegistry
    participant D as DdsdTopology
    participant S as SocomTransport
    participant A as AdminTopicPublisher
    participant P as DdsPublishService
    participant Q as DdsSubscribeService
    participant B as AdminTopicSubscriber
    Main->>R: Create(config, stack, capacity)
    R->>T: BuildTypeRegistry(config, capacity)
    R->>D: BuildDomains(config, stack)
    R->>D: BuildTopics(config, domains, registry)
    opt explicit discovery enabled
    R->>D: admin::CreateAll(domains, config)
    end
    R->>S: Create(kDdsd, transport config)
    R->>S: PrepareStorage(config, registry, capacity)
    R->>A: construct
    R->>S: SetAvailabilityHandler(...)
    R->>P: Create(config, domains, topics, capacity)
    R->>S: SetDataHandler(...)
    R->>Q: Create(config, domains, topics, transport, capacity)
    opt receive routes and admin topics
    R->>B: subscribe_admin_topic(...)
    end
    R-->>Main: prepared runtime or error
    Main->>R: Start()
    R->>S: Start()
    alt transport started
    R->>D: stack.StartDispatch()
    alt dispatch failed
    R->>D: stack.StopDispatchAndDrain()
    R->>S: StopIngressAndDrain()
    else success
    R-->>Main: Running
    end
    else transport failed
    R-->>Main: Failed
    end
```

[Editable PlantUML source](initialization_sequence.puml)

### Shutdown sequence

```mermaid
sequenceDiagram
    autonumber
    actor Main as Main
    participant R as DdsdRuntime
    participant D as IDdsStack
    participant S as SocomTransport
    participant A as Admin reader(s)
    participant Q as DdsSubscribeService
    participant P as DdsPublishService
    Main->>R: StopAndDrain()
    R->>R: wait for Starting/Stopping to finish
    R->>D: StopDispatchAndDrain()
    R->>S: StopIngressAndDrain()
    loop each admin reader
    R->>A: StopCallbacksAndDrain()
    end
    R->>Q: StopAndDrain()
    R->>P: StopAndDrain()
    R->>S: ReleaseResources()
    R-->>Main: Stopped
    Note over R: A reported drain failure stops the sequence and leaves lifecycle Failed.
```

[Editable PlantUML source](shutdown_sequence.puml)

### Class view

```mermaid
classDiagram
    direction TB
    class DdsdRuntime {
        Create()
        Start()
        StopAndDrain()
        ~DdsdRuntime()
        DdsdRuntime()
        Capacity()
        lifecycle_mutex_
        lifecycle_cv_
        lifecycle_
        shutdown_succeeded_
        type_registry_
        capacity_
        stack_
        domains_
        topics_
        transport_
        publisher_
        subscriber_
        admin_topics_
        availability_registry_
        admin_publisher_
        admin_subscriber_
    }
    class Lifecycle {
    }
    DdsdRuntime *-- AdminTopicPublisher : admin_publisher_
    DdsdRuntime *-- AdminTopicSubscriber : admin_subscriber_
    DdsdRuntime *-- DdsPublishService : publisher_
    DdsdRuntime *-- DdsSubscribeService : subscriber_
    DdsdRuntime *-- IDdsStack : stack_
    DdsdRuntime *-- SocomTransport : transport_
```

[Editable PlantUML source](class_view.puml)

## Interface declaration references

The class view is derived from the supplied header declarations. Method names are shown without full signatures; consult the declarations for parameter types, access qualifiers and overloads. Ownership edges are shown for detected smart-pointer members; borrowed references are explained in the behavioural sections.

- [ddsd/DdsdRuntime.h](../../../include/ddsd/DdsdRuntime.h)

## Construction walkthrough

`DdsdRuntime::Create` takes ownership of the supplied stack and stores the capacity. It builds the type registry first because topic creation requires datatype information. `BuildDomains` precedes `BuildTopics`; optional Admin Topics are created only when explicit discovery is enabled. Every failed Result is returned immediately.

The transport is created with `TransportRole::kDdsd` and `PrepareStorage` receives the configuration, registry and capacity. The AdminTopicPublisher is constructed even before the availability callback is installed. For outgoing routes the callback maps the boolean to `kAvailable` or `kUnavailable` and calls `PublishAvailability`; its result is discarded. Without outgoing routes a no-op callback is registered. The data callback borrows the publisher pointer and calls `OnGatewayMessage`. The subscription service receives the transport as both sender and control interface. For incoming routes the availability registry is initialized and the Admin subscriber is created only if Admin Topics and receive domains exist.

## Start and failure transitions

Start holds the lifecycle mutex only while checking and changing the state. Running is idempotent; any state other than Prepared is rejected. The transition to Starting occurs before calling transport Start. If transport startup succeeds, stack dispatch starts. A dispatch startup failure stops and drains dispatch, then stops and drains transport ingress; inability to drain dispatch terminates the process. The final state is Running or Failed and the condition variable is notified. StopAndDrain waits until neither Starting nor Stopping is active, so destruction cannot race an unfinished startup transition.



## Implementation navigation

These symbols are source navigation aids (including calls made by the component), not additional API guarantees.

- [`src/ddsd/DdsdRuntime.cpp`](../../../src/ddsd/DdsdRuntime.cpp): `DdsdRuntime::Create`, `SocomTransport::Create`, `DdsPublishService::Create`, `DdsSubscribeService::Create`, `DdsdRuntime::Start`, `DdsdRuntime::StopAndDrain`.
