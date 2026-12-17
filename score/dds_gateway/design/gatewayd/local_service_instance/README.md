<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# Local service instance and event forwarding

## Responsibilities
One instance represents one configured service and owns the optional GenericProxy and event contexts. Create resolves each event datatype through TypeRegistry and rejects missing types or duplicate event IDs. A context retains the event ID, datatype and configured queue depth. Multiple route indices do not cause repeated serialization here: DDSD performs destination fan-out.

## Binding and subscription
BindProxy moves the discovered GenericProxy into the instance and resolves configured event names against the proxy's owned events. Missing events are logged. Subscribe checks the proxy and callback state, skips missing or already subscribed events, registers a receive handler with a weak reference to CallbackState, and subscribes using the configured sample count. Failed event subscriptions can be retried on re-offer.

## Event use case
OnEvent executes in the mw::com callback context. GetNewSamples delivers native sample pointers. ForwardSample rejects null sample/type, acquires forwarding admission, allocates a transport sample for the pre-resolved service index, takes a writable subspan after kMessageHeaderBytes, serializes directly into that span, and calls SendSerialized with the event ID and written length. There is no intermediate application serialization buffer in this path. The transport sample is moved into the send call. A failed allocation or serialization does not produce a valid outgoing sample; the sample object manages its ownership on scope exit. The native pointer is used only during sample processing.

## Admission and cleanup
BeginForward increments in-flight count only when forwarding is enabled and not permanently closed. EndForward decrements and signals drain waiters when zero. DisableForwarding prevents new admissions without invalidating already admitted work. CleanupBinding closes or disables admission, unregisters handlers and unsubscribes, waits for callbacks and forwarding as implemented, and releases binding resources. Weak callback references avoid keeping the instance alive solely because a handler remains registered.


## Source references

- [LocalServiceManager](../../../src/gatewayd/LocalServiceManager.cpp)
- [LocalServiceInstance](../../../src/gatewayd/LocalServiceInstance.cpp)
- [GatewayRuntime](../../../src/gatewayd/GatewayRuntime.cpp)


## Dynamic view

```mermaid
sequenceDiagram
    autonumber
    participant P as GenericProxy
    participant I as LocalServiceInstance
    participant S as DynamicSerializer
    participant T as SocomTransport
    P->>I: receive handler / OnEvent
    I->>P: GetNewSamples
    loop native samples
    P->>I: sample callback
    I->>I: BeginForward
    alt admitted
    I->>T: Allocate(service_index)
    alt allocation succeeds
    I->>S: Serialize(native, CDR span)
    alt serialization succeeds
    I->>T: SendSerialized(index,event,sample,size)
    else failure
    I->>I: release sample by scope
    end
    end
    I->>I: EndForward
    else not admitted
    I->>I: skip sample
    end
    end
```

[Editable PlantUML source](event_forward.puml)


## Implementation navigation

These symbols are source navigation aids (including calls made by the component), not additional API guarantees.

- [`src/gatewayd/LocalServiceInstance.cpp`](../../../src/gatewayd/LocalServiceInstance.cpp): `Unistd::Default`, `DynamicSerializer::Serialize`, `CallbackState::TryEnter`, `CallbackState::Leave`, `CallbackState::Open`, `CallbackState::Close`, `CallbackState::WaitForDrain`, `CallbackState::Detach`, `CallbackAdmission::CallbackAdmission`, `CallbackAdmission::Owner`, `ForwardAdmission::ForwardAdmission`, `LocalServiceInstance::LocalServiceInstance`, `LocalServiceInstance::Initialize`, `LocalServiceInstance::BindProxy`, `LocalServiceInstance::Subscribe`, `LocalServiceInstance::EnableForwarding`, `LocalServiceInstance::DisableForwarding`, `LocalServiceInstance::DrainForwarding`.
