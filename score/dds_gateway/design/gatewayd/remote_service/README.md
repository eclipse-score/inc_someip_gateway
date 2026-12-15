<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# Remote service design

A remote DDS service must appear as an ordinary local mw::com provider. The gateway therefore retains one GenericSkeleton per configured ServiceKey (service ID, instance ID). Its lifetime is independent of the availability of the remote provider. This avoids rebuilding the routing registry on every offer and gives the receive path stable event addresses.

## Initialization and ownership

`RemoteServiceManager::Initialize` checks remote service and event capacities and validates optional legacy native size/alignment metadata against compiled types. It builds a temporary map of unique service keys and instance specifiers, rejecting empty groups and duplicate entries. Only after every instance is successfully created is the map swapped into the live registry. Each `RemoteServiceInstance::Create` resolves each event datatype, builds `EventInfo` metadata with native size and alignment, creates the GenericSkeleton and moves it into its final owner before caching event pointers. Event contexts retain datatype, native size and maximum serialized size. The registry remains structurally immutable until destruction. The serializer and type registry outlive these references.

## Availability lifecycle

The transport handler in GatewayRuntime ignores the provider argument and routes by ServiceKey. `OnAvailability` serializes lifecycle operations with disconnect and shutdown using `registry_mutex_`. An available notification invokes `Offer`, which takes `operation_mutex_`, rejects shutdown or an already offered instance with closed admission, and calls native `OfferService`. Only successful native offer opens delivery admission. On failure it attempts StopOfferService and leaves admission closed; transactional native rollback is an explicit TODO. Duplicate offers with open admission succeed without reoffering.

On withdrawal, `StopOffer` closes admission and waits for admitted deliveries to complete before calling native StopOfferService. This preserves the lifetime of allocated native samples and prevents new deliveries after closure. It does not guarantee delivery of samples still queued elsewhere. The skeleton and cached event contexts survive withdrawal. A later fresh available notification can reopen the same instance.

## Incoming sample

`OnData` performs immutable registry lookup without the global lifecycle mutex. `DeliveryAdmission` increments the service-local in-flight count only if admission is open. The event context is looked up by event ID; null CDR, lengths below four bytes and lengths above the compiled bound are rejected. `GenericSkeletonEvent::Allocate` obtains a native LoLa sample. `DynamicSerializer::Deserialize` writes directly into that sample, not into an intermediate native buffer. Only successful decoding transfers ownership through Send. On errors the local sample is destroyed before the admission guard exits. The guard decrements the in-flight count and notifies drain waiters at zero.

## Disconnect and shutdown

OnDdsdDisconnected closes all services before withdrawing each under the registry lifecycle mutex. OnDdsdConnected intentionally does nothing: only fresh SOCom availability can restore an offer. Shutdown sets stopping, closes all admission, then shuts down each instance; repeated shutdown is harmless. The runtime drains transport ingress before destroying the registry.

## Concurrency and limits

The manager lifecycle mutex can serialize unrelated service offers; the instance operation mutex serializes offer/withdraw/shutdown; the delivery mutex protects admission, offered state and count. The condition-variable wait releases the delivery mutex. There is no bounded drain timeout in this implementation. Native Allocate/Send concurrency and serializer reentrancy require verification; native mw::com offer/withdraw may allocate. Do not claim allocation-free operation or a certified safety bound.

## Source references

[Manager](../../../src/gatewayd/RemoteServiceManager.cpp) · [Instance](../../../src/gatewayd/RemoteServiceInstance.cpp) · [Runtime](../../../src/gatewayd/GatewayRuntime.cpp)

## Incoming

```mermaid
sequenceDiagram
    autonumber
    participant T as SOCom
    participant R as GatewayRuntime
    participant M as RemoteServiceManager
    participant I as RemoteServiceInstance
    participant S as GenericSkeleton
    participant D as DynamicSerializer
    participant A as mw::com Consumer
    T->>R: Accepted AVAILABLE snapshot
    R->>M: OnAvailability(key,true)
    M->>I: Offer()
    I->>S: OfferService()
    I->>I: Open delivery admission
    T->>R: Validated CDR
    R->>M: OnData(key,event,CDR)
    M->>I: ForwardEvent
    I->>I: Acquire delivery admission
    I->>S: Allocate native sample
    I->>D: Deserialize into native slot
    I->>S: Send native sample
    S->>A: Event notification
    I->>I: Release admission
```

[Editable PlantUML source](incoming.puml)

## Withdrawal

```mermaid
sequenceDiagram
    autonumber
    participant T as SOCom
    participant M as RemoteServiceManager
    participant I as RemoteServiceInstance
    participant S as GenericSkeleton
    T->>M: UNAVAILABLE
    M->>I: StopOffer
    I->>I: Close admission
    I->>I: Wait for in-flight deliveries
    I->>S: StopOfferService
    I->>I: Retain skeleton; offered=false
    T->>M: Fresh AVAILABLE
    M->>I: Offer
    I->>S: OfferService
    I->>I: Open admission
```

[Editable PlantUML source](withdrawal.puml)


## Service registry and initialization contract

The remote manager builds a temporary map of `ServiceKey` to owned instances. It validates configured service and event counts against RuntimeCapacity, checks optional native size/alignment metadata against compiled types, and rejects duplicate specifiers or service keys and empty event lists. Only after every instance is constructed does it swap the map into the published registry. Unlike local discovery, remote skeleton construction does not wait for a remote offer. The skeleton and cached event contexts remain valid across offer cycles.

The manager's lifecycle mutex serializes availability callbacks, disconnect and shutdown. It is held across native offer/withdraw operations, so lifecycle operations for unrelated services can wait for each other. Data lookup uses the immutable registry without that mutex. Per-instance operation mutex serializes Offer, StopOffer and Shutdown; delivery mutex protects admission, offered state and in-flight count. The condition-variable wait releases the delivery mutex while admitted callbacks finish.

A successful OfferService opens delivery admission. A duplicate offer is accepted only if the existing offer is still accepting delivery. On native offer failure, the implementation attempts StopOfferService and leaves admission closed. The transport acknowledgement is independent of this native result; a received snapshot does not guarantee application availability.

### Withdrawal while a sample is being decoded

Suppose a data callback has entered delivery and allocated a native sample when an unavailable notification arrives. Withdrawal closes admission before waiting. The admitted callback may finish decoding and send; a new callback fails admission. The native sample is destroyed or transferred before the RAII delivery guard decrements the count. Only after the count reaches zero does withdrawal call StopOfferService. Thus withdrawal does not destroy storage still owned by an admitted callback. The wait has no configured timeout. A subsequent valid availability notification can offer the retained skeleton again. On peer loss the manager first closes all services, then withdraws them individually. Link-up alone never offers a skeleton.


```mermaid
sequenceDiagram
 participant D as Data callback
 participant I as RemoteServiceInstance
 participant W as Availability callback
 participant S as GenericSkeleton
 D->>I: BeginDelivery
 D->>S: Allocate
 W->>I: StopOffer
 I->>I: Close admission and wait
 D->>S: Deserialize and Send
 D->>I: EndDelivery
 I->>S: StopOfferService
 I-->>W: Withdrawal complete
```

[Editable PlantUML source](withdrawal_drain.puml)
