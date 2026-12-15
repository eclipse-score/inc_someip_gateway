<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# Local service discovery and availability

## Motivation and identity
A configured service is not necessarily offered. The manager separates configuration, discovery, and the ability to forward data. ServiceKey is the pair of service_id and instance_id. The deployment contract is one provider per key; multiple handles cause a warning and first-handle selection, not load balancing. Distinct instances of the same service type require distinct keys.

## Initialization and discovery
Initialize prepares registry entries and snapshot storage. StartDiscovery creates an InstanceSpecifier from each configured service and registers GenericProxy::StartFindService. A discovery handle is retained for StopFindService. The registry is structurally immutable after initialization; the source relies on mw::com serialization of discovery callbacks and separately protects publication state.

## Offer while connected or disconnected
OnDiscoveryChanged admits the callback through LifecycleGate. Empty handles invoke HandleStopOffer. Otherwise the first discovery creates GenericProxy from the primary handle, binds it to the existing LocalServiceInstance and subscribes to events. Subsequent offers reuse the proxy and retry subscriptions. HandleOffer updates the authoritative snapshot under publication_mutex_, marks it ready, registers availability with SOCom and reconciles forwarding. Registration is independent of connection state: an offered connector can exist before a peer connects.

The forwarding predicate is exactly connected_ && available && ready_to_publish && !publication_pending. Thus discovery alone does not authorize payload transfer. SendAvailability success clears pending and attempts; failure retains pending and logs the attempt. Attempts are bounded by kMaxPublicationAttempts. The snapshot is current state, not a FIFO of historical Offer/StopOffer operations.

## StopOffer while connected or disconnected
HandleStopOffer disables forwarding and records unavailable under the publication mutex, then sets ready_to_publish false. It releases the mutex before waiting for admitted forwarding operations to drain. It reacquires the mutex, marks the state ready, registers StopOffer even when disconnected and reconciles forwarding. This ordering prevents a concurrent connection callback from applying withdrawal before already admitted sends drain.

## Reconnection
OnDdsdConnected sets the connection epoch and connected flag, retries only pending ready registrations, then reconciles every entry. Successful registrations are maintained by SOCom; the manager does not resend every successful registration. OnDdsdDisconnected ignores mismatched epochs, clears connected and disables forwarding without discarding local discovery state.


## Source references

- [LocalServiceManager](../../../src/gatewayd/LocalServiceManager.cpp)
- [LocalServiceInstance](../../../src/gatewayd/LocalServiceInstance.cpp)
- [GatewayRuntime](../../../src/gatewayd/GatewayRuntime.cpp)


## Dynamic view

```mermaid
sequenceDiagram
    autonumber
    participant D as mw::com discovery
    participant M as LocalServiceManager
    participant I as LocalServiceInstance
    participant T as SocomTransport
    D->>M: OnDiscoveryChanged(handles)
    alt handles nonempty
    opt first discovery
    M->>I: BindProxy
    end
    M->>I: Subscribe
    M->>M: UpdateSnapshotEntry(true)
    M->>T: SendAvailability(index,true)
    M->>I: Reconcile forwarding
    else empty handles
    M->>I: DisableForwarding
    M->>M: unavailable, not ready
    M->>I: DrainForwarding (without publication mutex)
    M->>M: ready
    M->>T: SendAvailability(index,false)
    end
```

[Editable PlantUML source](offer_stop.puml)


## Implementation navigation

These symbols are source navigation aids (including calls made by the component), not additional API guarantees.

- [`src/gatewayd/LocalServiceManager.cpp`](../../../src/gatewayd/LocalServiceManager.cpp): `GenericProxy::StartFindService`, `Unistd::Default`, `LocalServiceManager::LocalServiceManager`, `LocalServiceManager::Initialize`, `LocalServiceInstance::Initialize`, `LocalServiceManager::StartDiscovery`, `InstanceSpecifier::Create`, `LocalServiceManager::OnDdsdConnected`, `LocalServiceManager::OnDdsdDisconnected`, `GenericProxy::StopFindService`, `LocalServiceManager::StopDiscoveryAndDrain`, `LocalServiceManager::Shutdown`, `LocalServiceManager::OnDiscoveryChanged`, `LocalServiceManager::HandleStopOffer`, `LocalServiceManager::HandleOffer`, `LocalServiceManager::ReconcileForwardingLocked`, `LocalServiceManager::BindDiscoveredProxy`, `GenericProxy::Create`.
