<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# Data subscription: DDS to SOCom

`DdsSubscribeService::Create` resolves service resources, creates a reader per configured event/domain and sets reader history depth from queue depth. Each reader has a `SocomSampleSink` bound to the service index and event. `CycloneDdsDataReader` takes serialized data, acquires a sink buffer, copies serialized fragments, releases native references and commits the copied size. On copy failure it aborts the sink. Gatewayd now implements remote GenericSkeleton delivery; transport acceptance and application delivery remain distinct outcomes.

## Implementation references

- [`src/ddsd/DdsSubscribeService.cpp`](../../../src/ddsd/DdsSubscribeService.cpp)
- [`include/ddsd/SocomSampleSink.h`](../../../include/ddsd/SocomSampleSink.h)
- [`src/ddsd/adapter/cyclonedds/CycloneDdsDataReader.cpp`](../../../src/ddsd/adapter/cyclonedds/CycloneDdsDataReader.cpp)
- [`src/gatewayd/RemoteServiceManager.cpp`](../../../src/gatewayd/RemoteServiceManager.cpp)

## Reader construction and receive use case
Each configured receive route is resolved to a transport ServiceIndex before dispatch starts. The service creates a reader and a dedicated SocomSampleSink for each configured event/domain pair. The reader history depth is the route queue depth (fallback 1). The sink holds a borrowed TransportSender reference and the resolved index/event; the service owns the context and reader. The expected provider is required when constructing the service-index map, but the application sample sink does not itself validate an on-wire provider identity.

`dispatch_samples` takes one serialized sample with `dds_takecdr`. Negative return is an error; zero means no sample. Invalid-data samples are unreferenced without forwarding. For application data, Acquire checks MaxPayloadBytes, obtains a writable sample and returns the payload region after MessageHeader. The reader iterates serialized fragments using `ddsi_serdata_to_ser_ref`, copies each fragment into the target, releases each fragment reference and finally releases the original serdata. Commit checks the exact acquired length and moves the sample to SendSample. Failed acquisition drops the sample; invalid fragment aborts the sink. Admin samples instead use the bounded internal admin buffer and callback path. This is not a zero-copy receive path: the explicit fragment memcpy remains.

### Receive sample sequence

```mermaid
sequenceDiagram
    autonumber
    participant D as CycloneDdsDispatcher
    participant R as CycloneDdsDataReader
    participant C as CycloneDDS
    participant S as SocomSampleSink
    participant T as SocomTransport
    participant P as SOCom peer
    D->>R: DispatchData()
    R->>C: dds_takecdr(..., 1, ...)
    alt valid sample
    R->>S: Acquire(total_size, target)
    S->>T: MaxPayloadBytes(index)
    S->>T: Allocate(index, event)
    alt acquired
    S-->>R: writable payload region
    loop each serialized fragment
    R->>C: ddsi_serdata_to_ser_ref(...)
    R->>R: validate fragment and memcpy
    R->>C: ddsi_serdata_to_ser_unref(...)
    end
    R->>C: ddsi_serdata_unref(sd)
    alt all fragments valid
    R->>S: Commit(copied)
    S->>T: SendSample(index, event, move(sample), bytes)
    T->>P: SOCom event send (if admitted)
    T-->>S: result
    else invalid fragment
    R->>S: Abort()
    end
    else allocation rejected
    R->>C: ddsi_serdata_unref(sd)
    end
    else invalid data
    R->>C: ddsi_serdata_unref(sd)
    else no sample or take error
    R-->>D: no forwarding
    end
```

[Editable PlantUML source](receive_sample_sequence.puml)

### Class view

```mermaid
classDiagram
    direction TB
    class SubscribeRouteContext {
    }
    class DdsSubscribeService {
        StopAndDrain()
        ~DdsSubscribeService()
        DdsSubscribeService()
        DdsSubscribeService()
        transport_
        callback_drain_
        route_contexts_
        readers_
    }
    class SocomSampleSink {
        MaxPayloadBytes()
        Allocate()
        emplace()
        wdata()
        sizeof()
        data()
        size()
        reset()
        expected_
        has_value()
        index_
        event_
        sample_
        expected_
    }
    DdsSubscribeService *-- IDdsDataReader : readers_
    DdsSubscribeService *-- SubscribeRouteContext : route_contexts_
```

[Editable PlantUML source](class_view.puml)

## Interface declaration references

The class view is derived from the supplied header declarations. Method names are shown without full signatures; consult the declarations for parameter types, access qualifiers and overloads. Ownership edges are shown for detected smart-pointer members; borrowed references are explained in the behavioural sections.

- [ddsd/DdsSubscribeService.h](../../../include/ddsd/DdsSubscribeService.h)
- [ddsd/SocomSampleSink.h](../../../include/ddsd/SocomSampleSink.h)


## Implementation navigation

These symbols are source navigation aids (including calls made by the component), not additional API guarantees.

- [`src/ddsd/DdsSubscribeService.cpp`](../../../src/ddsd/DdsSubscribeService.cpp): `DdsSubscribeService::DdsSubscribeService`, `DdsSubscribeService::Create`, `DdsSubscribeService::StopAndDrain`.


## Route construction and sample lifetime

For each remote service, initialization resolves a transport index using the **local** provider ID and the DDS-to-mw::com direction. The expected remote provider is used for discovery filtering, not as the local transport resource identity. Each event receives a reader and its own `SocomSampleSink`; the configured queue depth becomes reader history depth. Missing domain/topic, failed reader creation or failed sink registration aborts construction. The sink is bound to the route's event ID and service index before dispatch begins.

When a DDS sample is taken, the sink requests a writable transport sample. The destination excludes the 16-byte local header. DDS serialized fragments are copied directly into that destination. Commit calls the transport send operation with the actual byte count; abort releases the sample. The sink cannot retain a borrowed DDS fragment beyond the adapter's reference lifetime. If logical availability has not synchronized, allocation fails and the taken DDS sample is discarded. There is no application-level replay queue for that sample.

During shutdown, callback admission closes and each reader is stopped and drained. Contexts and sinks must remain alive until their readers can no longer invoke them. The destructor explicitly avoids destroying contexts if drain cannot be established; this is a lifetime protection measure, not a normal resource-reclamation path.
