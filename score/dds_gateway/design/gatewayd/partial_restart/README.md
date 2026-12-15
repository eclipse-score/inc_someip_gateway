<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# Gatewayd connection loss and restart

A local application may remain offered while DDSD is absent. The manager's snapshot represents local availability independently of DDSD reachability. Losing the connection disables forwarding but does not withdraw the original application service. On reconnect the runtime increments connection_epoch_, calls the local manager, retries failed registrations and enables forwarding only for eligible services. SOCom retains current logical state and synchronizes it using request, snapshot and acknowledgement messages. A StopOffer during downtime changes the current registration to unavailable, so recovery is based on current state rather than historical samples.

A Gatewayd process restart reconstructs the registry and starts fresh mw::com discovery. No persistent on-disk snapshot is established by this code. The incoming remote application recovery path is described in the parent README.


## Source references

- [LocalServiceManager](../../../src/gatewayd/LocalServiceManager.cpp)
- [LocalServiceInstance](../../../src/gatewayd/LocalServiceInstance.cpp)
- [GatewayRuntime](../../../src/gatewayd/GatewayRuntime.cpp)


## Dynamic view

```mermaid
sequenceDiagram
    autonumber
    participant A as Local provider
    participant L as LocalServiceManager
    participant T as SocomTransport
    participant D as DDSD
    T->>L: OnDdsdDisconnected(epoch)
    L->>L: connected=false, disable forwarding
    alt local provider stops while disconnected
    A->>L: discovery callback(empty handles)
    L->>L: disable / drain, snapshot=false
    L->>T: SendAvailability(index,false)
    else local provider stays offered
    L->>L: retain current available snapshot
    end
    D->>T: native heartbeat progress (poll)
    T->>L: OnDdsdConnected(new epoch)
    D->>T: SOCom request current logical state
    L->>L: connected=true
    loop pending and ready entries only
    L->>T: SendAvailability(index,current state)
    end
    L->>L: reconcile each forwarding gate
```

[Editable PlantUML source](reconnect.puml)


## Implementation navigation

These symbols are source navigation aids (including calls made by the component), not additional API guarantees.

- [`src/gatewayd/LocalServiceManager.cpp`](../../../src/gatewayd/LocalServiceManager.cpp): `GenericProxy::StartFindService`, `Unistd::Default`, `LocalServiceManager::LocalServiceManager`, `LocalServiceManager::Initialize`, `LocalServiceInstance::Initialize`, `LocalServiceManager::StartDiscovery`, `InstanceSpecifier::Create`, `LocalServiceManager::OnDdsdConnected`, `LocalServiceManager::OnDdsdDisconnected`, `GenericProxy::StopFindService`, `LocalServiceManager::StopDiscoveryAndDrain`, `LocalServiceManager::Shutdown`, `LocalServiceManager::OnDiscoveryChanged`, `LocalServiceManager::HandleStopOffer`, `LocalServiceManager::HandleOffer`, `LocalServiceManager::ReconcileForwardingLocked`, `LocalServiceManager::BindDiscoveredProxy`, `GenericProxy::Create`.
