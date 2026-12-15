<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# Gatewayd current implementation

GatewayRuntime owns the transport, type registry and local/remote managers. LocalServiceManager discovers and binds GenericProxy instances; RemoteServiceManager creates persistent GenericSkeleton instances and controls their availability and native event delivery.


## Component architecture

Logical component view; arrows indicate communication or dependencies, not C++ ownership.

```mermaid
flowchart TD
    subgraph GW["Gatewayd — ASIL-B target"]
        R["GatewayRuntime"]
        C["Configuration parser"]
        T["TypeRegistry"]
        L["LocalServiceManager"]
        I["LocalServiceInstance"]
        P["GenericProxy"]
        S["DynamicSerializer"]
        M["RemoteServiceManager"]
        N["RemoteServiceInstance"]
        K["GenericSkeleton"]
        X["SocomTransport"]
    end
    A["mw::com applications"]
    D["DDSD"]
    R --> C
    R --> T
    R --> L
    R --> M
    R --> X
    L --> I
    A -->|LoLa| P
    I --> P
    I --> S
    T -->|type metadata| S
    I -->|serialized sample| X
    X -->|availability / data| M
    M --> N
    N --> K
    K -->|LoLa| A
    X -->|SOCom| D
```

[Editable PlantUML source](component_view.puml)


## Implementation references

- [`src/gatewayd/GatewayRuntime.cpp`](../../src/gatewayd/GatewayRuntime.cpp)
- [`src/gatewayd/LocalServiceManager.cpp`](../../src/gatewayd/LocalServiceManager.cpp)
- [`src/gatewayd/LocalServiceInstance.cpp`](../../src/gatewayd/LocalServiceInstance.cpp)
- [`src/gatewayd/RemoteServiceManager.cpp`](../../src/gatewayd/RemoteServiceManager.cpp)
- [`src/gatewayd/RemoteServiceInstance.cpp`](../../src/gatewayd/RemoteServiceInstance.cpp)

### Class view

```mermaid
classDiagram
    direction TB
    class GatewayRuntime {
        +Start()
        +Shutdown()
        -PrepareRuntimeStorage()
        -RegisterTransportCallbacks()
    }
    class LocalServiceManager {
        +Initialize()
        +StartDiscovery()
        +OnDdsdConnected()
        +OnDdsdDisconnected()
        -HandleOffer()
        -HandleStopOffer()
        -PublishSnapshotEntry()
    }
    class LocalServiceInstance {
        +BindProxy()
        +Subscribe()
        +DisableForwarding()
        +DrainForwarding()
        -ForwardSample()
    }
    class RemoteServiceManager
    class RemoteServiceInstance
    class GenericSkeleton
    class GenericProxy
    class SocomTransport
    class TypeRegistry
    class DynamicSerializer
    class ParsedConfig
    GatewayRuntime *-- LocalServiceManager
    GatewayRuntime *-- RemoteServiceManager
    GatewayRuntime *-- SocomTransport
    GatewayRuntime *-- TypeRegistry
    GatewayRuntime *-- DynamicSerializer
    GatewayRuntime *-- ParsedConfig
    LocalServiceManager *-- "0..*" LocalServiceInstance
    LocalServiceInstance *-- "0..1" GenericProxy
    LocalServiceInstance --> SocomTransport : borrowed
    LocalServiceInstance --> DynamicSerializer : borrowed
    LocalServiceManager --> TypeRegistry : borrowed
    RemoteServiceManager ..> RemoteServiceInstance : architectural
    RemoteServiceInstance ..> GenericSkeleton : architectural
    style RemoteServiceManager fill:#dddddd,stroke:#888,color:#444
    style RemoteServiceInstance fill:#dddddd,stroke:#888,color:#444
    style GenericSkeleton fill:#dddddd,stroke:#888,color:#444
```

[Editable PlantUML source](class_view.puml)

## Interface declaration references

The class view is derived from the supplied header declarations. Method names are shown without full signatures; consult the declarations for parameter types, access qualifiers and overloads. Ownership edges are shown for detected smart-pointer members; borrowed references are explained in the behavioural sections.

- [gatewayd/GatewayRuntime.h](../../include/gatewayd/GatewayRuntime.h)
- [gatewayd/LocalServiceManager.h](../../include/gatewayd/LocalServiceManager.h)
- [gatewayd/LocalServiceInstance.h](../../include/gatewayd/LocalServiceInstance.h)
- [gatewayd/RemoteServiceManager.h](../../include/gatewayd/RemoteServiceManager.h)
- [gatewayd/RemoteServiceInstance.h](../../include/gatewayd/RemoteServiceInstance.h)


## Design rationale and boundaries

Gatewayd is the local application-facing half of the gateway. Keeping native sample access and serialization here allows DDSD to operate on serialized bytes without interpreting the application's native ABI. The configuration and type registry outlive service instances because event contexts borrow type information. The runtime owns the transport and managers; a local manager owns one persistent LocalServiceInstance per configured service key. A persistent instance is not the same as an already bound GenericProxy: the proxy is created only when discovery returns a handle.

The incoming application-facing path uses RemoteServiceManager and RemoteServiceInstance to offer, withdraw and deliver events through GenericSkeleton.

## Detailed design

- [Runtime lifecycle](runtime/README.md)
- [Local service discovery and availability](local_service_manager/README.md)
- [Event reception and forwarding](local_service_instance/README.md)
- [Remote service boundary](remote_service/README.md)
- [Connection recovery](partial_restart/README.md)
- [Concurrency and lifetime](concurrency/README.md)


## Implementation navigation

These symbols are source navigation aids (including calls made by the component), not additional API guarantees.

- [`src/gatewayd/RemoteServiceInstance.cpp`](../../src/gatewayd/RemoteServiceInstance.cpp): `DeliveryAdmission::DeliveryAdmission`, `RemoteServiceInstance::RemoteServiceInstance`, `RemoteServiceInstance::Create`, `RemoteServiceInstance::Offer`, `RemoteServiceInstance::CloseDelivery`, `RemoteServiceInstance::StopOffer`, `RemoteServiceInstance::ForwardEvent`, `RemoteServiceInstance::IsOffered`, `RemoteServiceInstance::Shutdown`, `RemoteServiceInstance::BeginDelivery`, `RemoteServiceInstance::EndDelivery`, `RemoteServiceInstance::CloseAndDrainDelivery`.
- [`src/gatewayd/main.cpp`](../../src/gatewayd/main.cpp): `Unistd::Default`, `GatewayRuntime::Create`.
- [`src/gatewayd/GatewayRuntime.cpp`](../../src/gatewayd/GatewayRuntime.cpp): `GatewayRuntime::GatewayRuntime`, `GatewayRuntime::Create`, `GatewayRuntime::PrepareRuntimeStorage`, `SocomTransport::Create`, `GatewayRuntime::RegisterTransportCallbacks`, `GatewayRuntime::OnDdsdConnected`, `GatewayRuntime::OnDdsdDisconnected`, `GatewayRuntime::Start`, `GatewayRuntime::Shutdown`, `GatewayRuntime::RollbackStartup`.
- [`src/gatewayd/LocalServiceManager.cpp`](../../src/gatewayd/LocalServiceManager.cpp): `GenericProxy::StartFindService`, `Unistd::Default`, `LocalServiceManager::LocalServiceManager`, `LocalServiceManager::Initialize`, `LocalServiceInstance::Initialize`, `LocalServiceManager::StartDiscovery`, `InstanceSpecifier::Create`, `LocalServiceManager::OnDdsdConnected`, `LocalServiceManager::OnDdsdDisconnected`, `GenericProxy::StopFindService`, `LocalServiceManager::StopDiscoveryAndDrain`, `LocalServiceManager::Shutdown`, `LocalServiceManager::OnDiscoveryChanged`, `LocalServiceManager::HandleStopOffer`, `LocalServiceManager::HandleOffer`, `LocalServiceManager::ReconcileForwardingLocked`, `LocalServiceManager::BindDiscoveredProxy`, `GenericProxy::Create`.
- [`src/gatewayd/LocalServiceInstance.cpp`](../../src/gatewayd/LocalServiceInstance.cpp): `Unistd::Default`, `DynamicSerializer::Serialize`, `CallbackState::TryEnter`, `CallbackState::Leave`, `CallbackState::Open`, `CallbackState::Close`, `CallbackState::WaitForDrain`, `CallbackState::Detach`, `CallbackAdmission::CallbackAdmission`, `CallbackAdmission::Owner`, `ForwardAdmission::ForwardAdmission`, `LocalServiceInstance::LocalServiceInstance`, `LocalServiceInstance::Initialize`, `LocalServiceInstance::BindProxy`, `LocalServiceInstance::Subscribe`, `LocalServiceInstance::EnableForwarding`, `LocalServiceInstance::DisableForwarding`, `LocalServiceInstance::DrainForwarding`.
- [`src/gatewayd/RemoteServiceManager.cpp`](../../src/gatewayd/RemoteServiceManager.cpp): `RemoteServiceManager::RemoteServiceManager`, `RemoteServiceManager::Initialize`, `RemoteServiceManager::OnAvailability`, `RemoteServiceManager::OnData`, `RemoteServiceManager::OnDdsdConnected`, `RemoteServiceManager::OnDdsdDisconnected`, `RemoteServiceManager::Shutdown`, `RemoteServiceManager::ApplyAvailability`, `RemoteServiceManager::CloseAllDelivery`.
