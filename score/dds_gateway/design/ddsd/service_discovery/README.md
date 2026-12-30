<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# Explicit service discovery

The transport availability handler installed by DDSD invokes `AdminTopicPublisher::PublishAvailability` for local routes. Remote Admin Topic samples are decoded, recorded and forwarded through SOCom after registry and provider checks. Admin readers use callback delivery rather than the application sample sink. A decrease in alive writer count triggers a domain-wide known-key sweep, not a per-writer no-writers decision. This is the current implementation.

## Implementation references

- [`src/ddsd/DdsdRuntime.cpp`](../../../src/ddsd/DdsdRuntime.cpp)
- [`src/ddsd/admin/AdminTopicSubscriber.cpp`](../../../src/ddsd/admin/AdminTopicSubscriber.cpp)
- [`src/ddsd/admin/AdminTopicPublisher.cpp`](../../../src/ddsd/admin/AdminTopicPublisher.cpp)

## Related documents

- [admin topic](admin_topic.md)
- [availability registry](availability_registry.md)

### Availability sequence

```mermaid
sequenceDiagram
    autonumber
    participant L as SocomTransport
    participant P as AdminTopicPublisher
    participant W as Admin writer(s)
    participant R as Remote admin reader
    participant A as AdminTopicSubscriber
    participant G as ServiceAvailabilityRegistry
    participant S as Remote SocomTransport
    L->>P: PublishAvailability(service, instance, provider, state)
    P->>P: find_admin_topic, prepare_payload
    loop matched domain contexts
    P->>W: write_cdr(encoded sample)
    W->>R: DDS sample
    end
    R->>A: OnAdminSampleAvailable(ctx, samples, count)
    loop samples
    A->>A: DecodeAdminTopicSample, remember key
    A->>G: Update(key, state, epoch)
    alt accepted and configured service/provider
    A->>S: SendAvailability(index, state == Available)
    else decode failure, stale or unconfigured
    A->>A: no forwarding
    end
    end
```

[Editable PlantUML source](availability_sequence.puml)

### Class view

```mermaid
classDiagram
    direction TB
    class AvailabilityRoute {
    }
    class AdminSubscriberContext {
    }
    class AdminTopicSubscriber {
        AdminTopicSubscriber()
        AdminTopicSubscriber()
        AdminTopicSubscriber()
        availability_indices_
        contexts_
    }
    class AdminTopicPublisher {
        AdminTopicPublisher()
        AdminTopicPublisher()
        AdminTopicPublisher()
        find_admin_topic()
        prepare_payload()
        publish_payload_to_topic()
        PublishAvailability()
        NextEpochFor()
        route_domain_index_
        domains_
        admin_topic_contexts_
        epoch_mutex_
        epoch_sequence_by_key_
        epoch_base_
    }
    class AvailabilityState {
    }
    class AdminTopicKey {
    }
    class AdminTopicSample {
    }
    class AdminTopicConfig {
    }
    class AdminTopicContext {
    }
    class ServiceAvailabilityRegistry {
        ServiceAvailabilityRegistry()
        ServiceAvailabilityRegistry()
        ServiceAvailabilityRegistry()
        Initialize()
        Update()
        Get()
        Size()
        mutex_
        entries_
    }
    class Entry {
    }
    AdminTopicSubscriber *-- AdminSubscriberContext : contexts_
```

[Editable PlantUML source](class_view.puml)

## Interface declaration references

The class view is derived from the supplied header declarations. Method names are shown without full signatures; consult the declarations for parameter types, access qualifiers and overloads. Ownership edges are shown for detected smart-pointer members; borrowed references are explained in the behavioural sections.

- [ddsd/admin/AdminTopicCodec.h](../../../include/ddsd/admin/AdminTopicCodec.h)
- [ddsd/admin/AdminTopicSubscriber.h](../../../include/ddsd/admin/AdminTopicSubscriber.h)
- [ddsd/admin/AdminTopicPublisher.h](../../../include/ddsd/admin/AdminTopicPublisher.h)
- [ddsd/admin/AdminTopicTypes.h](../../../include/ddsd/admin/AdminTopicTypes.h)
- [ddsd/admin/AdminTopicBuilder.h](../../../include/ddsd/admin/AdminTopicBuilder.h)
- [ddsd/admin/AdminTopicSchema.h](../../../include/ddsd/admin/AdminTopicSchema.h)
- [ddsd/admin/DdsServiceAvailabilityRegistry.h](../../../include/ddsd/admin/DdsServiceAvailabilityRegistry.h)


## Why an Admin Topic is necessary

DDS discovery establishes the existence and compatibility of DDS participants and endpoints. In the gateway, DDS entities can be created at initialization from configuration, before the local mw::com application offers its service. A matched DataWriter therefore does not prove that the underlying application is available. Conversely, an application can withdraw while DDSD remains alive. The gateway needs an application-level availability channel independent of event samples and endpoint matching.

The Admin Topic carries the current service availability as keyed data. Its key is provider_id, service_id, instance_id, rather than the event ID: all events belonging to one service instance share service availability. A configured Admin Topic per domain allows a receiver to learn availability even when no application event has been sent. Reliable delivery and transient-local history depth one are used to communicate the latest keyed state to compatible readers, subject to DDS resource and discovery conditions. This is state replication, not a history of every OfferService call.

## Publication use case

When SOCom reports a local service availability change, DDSD invokes AdminTopicPublisher::PublishAvailability. The publisher selects configured domains for the service, prepares the encoded sample and writes to the corresponding Admin Topic writers. Epoch generation uses a wall-clock seconds base and a per-key sequence protected by epoch_mutex_. This is the implemented ordering mechanism, not a globally persistent generation counter.

## Reception use case

OnAdminSampleAvailable iterates the serialized samples, decodes each sample and skips malformed data. It inserts the decoded key into the domain context's known_keys set. ApplyAndForward first updates the availability registry; if the registry rejects the update, forwarding stops. It then looks up the ServiceKey in the configured remote service index table, checks expected_provider_id and calls SendAvailability with the resolved index. Unknown keys or mismatched providers are not forwarded. SendAvailability failure is logged; registry acceptance is not equivalent to confirmed application delivery.

## Failure use case

A graceful withdrawal is represented by an explicit unavailable sample. A crashed DDSD cannot send that sample. The subscriber therefore also handles DDS liveliness changes. A negative alive-writer count change triggers a sweep of known keys in the affected domain using a synthetic epoch based on current wall-clock seconds. The implementation does not identify the individual lost writer; it is a domain-wide sweep. A nonnegative change does not restore availability. A fresh accepted Admin Topic sample follows the normal reception path. The current code must not be described as per-writer keyed NOT_ALIVE_NO_WRITERS handling.

## Worked example

Consider service 100, instance 1, provider 20001, with events 10 and 11 on domain 1. The event topics carry payloads independently. A single Admin Topic key (20001,100,1) carries availability for both. A second instance 2 has a different key and configured service index. The receiving DDSD checks provider and service identity before notifying SOCom. The domain-wide liveliness sweep may affect both known keys; it does not implement independent writer-loss attribution.


## Detailed reception sequence

```mermaid
sequenceDiagram
    autonumber
    participant D as DDS Admin reader
    participant C as OnAdminSampleAvailable
    participant R as Availability registry
    participant T as SOCom availability sender
    D->>C: serialized samples
    loop each sample
    C->>C: DecodeAdminTopicSample
    alt decode succeeds
    C->>C: insert known key
    C->>R: Update(key,state,epoch)
    alt accepted
    C->>C: lookup ServiceKey / check provider
    alt configured and expected
    C->>T: SendAvailability(index,state)
    T-->>C: result
    else unknown or unexpected
    C->>C: skip forwarding
    end
    else stale/rejected
    C->>C: skip forwarding
    end
    else malformed
    C->>C: log and continue
    end
    end
```

[Editable PlantUML source](admin_receive_detailed.puml)


## Implementation navigation

These symbols are source navigation aids (including calls made by the component), not additional API guarantees.

- [`src/ddsd/admin/AdminTopicSubscriber.cpp`](../../../src/ddsd/admin/AdminTopicSubscriber.cpp): `ISocomControl::ResolveService`.
- [`src/ddsd/admin/AdminTopicPublisher.cpp`](../../../src/ddsd/admin/AdminTopicPublisher.cpp): `AdminTopicPublisher::AdminTopicPublisher`, `AdminTopicPublisher::NextEpochFor`, `AdminTopicPublisher::PublishAvailability`.
