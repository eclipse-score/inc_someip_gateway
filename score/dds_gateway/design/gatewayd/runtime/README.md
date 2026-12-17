<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# Gatewayd runtime and lifecycle

## Motivation
The runtime coordinates dependencies whose callbacks can execute before Start returns. Constructing a transport is distinct from activating it. A service discovery callback may execute synchronously during StartFindService, so the transport storage and callback targets must already exist.

## Initialization use case
1. Create rejects a zero maximum IPC message size. The runtime takes ownership of configuration, registry and capacity.
2. PrepareRuntimeStorage creates an inactive SocomTransport with kGatewayd role, then prepares service storage using the configuration and type registry.
3. Construct LocalServiceManager with borrowed configuration, types, serializer and transport; construct RemoteServiceManager with configuration, types and serializer.
4. Initialize both managers. The runtime tolerates Unsupported at the specified preparation/initialization calls; other errors propagate.
5. Register link-up, link-down, availability and data handlers. Handlers check stopping_ before dispatching.
6. Start local discovery before transport Start. This allows a service already offered by an application to be registered before a DDSD peer exists.
7. Set started_ only after successful transport activation.

## Shutdown and rollback
Start and Shutdown hold lifecycle_mutex_. Shutdown sets stopping_, stops transport ingress and drains callbacks, shuts down local discovery and forwarding, invokes remote shutdown, destroys managers, then releases transport resources. Configuration and types remain alive until the runtime is destroyed. Startup rollback performs the same dependency-sensitive cleanup on whichever objects exist. A second Start while started or stopping returns PreconditionNotMet.


## Source references

- [GatewayRuntime](../../../src/gatewayd/GatewayRuntime.cpp)


## Dynamic view




## Complete startup and service lifecycle

### Preconditions and prepared objects

Both processes consume configuration and compiled type information. Gatewayd owns the configuration, registry and serializer for the lifetime of the managers. A configured service is not necessarily offered: preparation establishes resource identity, not application availability. `PrepareRuntimeStorage()` creates an inactive transport, prepares all service resources, constructs both managers and initializes them. `PrepareStorage()` sizes the resource table once, prepares both directions, creates the SOCom runtime, shared-memory configuration, binding and data connectors. Publisher connectors initially have disabled ownership. Successful preparation opens outgoing admission, including availability registration before Start.

`LocalServiceManager::Initialize()` resolves the transport index for each configured local service, creates the persistent LocalServiceInstance and reserves a snapshot slot. The initial snapshot is `(available=false, publication_pending=true, ready_to_publish=true, attempts=0)`. An unresolved index or failed instance initialization skips that service; other services remain usable. The registry is structurally stable after initialization. The GenericProxy itself is not created until a discovery handle is available.

### Use case A — provider already running, DDSD absent

1. GatewayRuntime registers all four transport callbacks before discovery or binding activation.
2. StartDiscovery constructs an InstanceSpecifier and calls GenericProxy::StartFindService. An already offered service may cause a synchronous callback on the startup thread, before the discovery handle has been returned.
3. The callback finds the pre-existing entry, binds a GenericProxy to the first discovered handle, subscribes configured events, then calls HandleOffer.
4. HandleOffer sets the authoritative snapshot available and calls SendAvailability with the resolved index. The transport records logical availability, advances the generation on a change and queues publication. This is a local registration, not a DDS packet; DDSD need not exist.
5. A successful registration clears publication_pending. Forwarding remains disabled because connected is false.
6. GatewayRuntime activates SOCom and starts the dedicated heartbeat worker and connection monitor. Startup can complete without DDSD.
7. When DDSD starts, the dedicated native mw::com heartbeat services exchange session and sequence samples by polling. DDSD requests the current logical state using its receive token; Gatewayd sends a snapshot and DDSD acknowledges the accepted generation. DDSD's availability callback publishes the corresponding Admin Topic state. The Gatewayd monitor reports link up, increments the epoch and reconciles forwarding. Only pending registrations are retried; successful ones are maintained by SOCom.

The ordering of peer availability callbacks and Gatewayd link monitoring is asynchronous; the diagram does not assert a cross-process scheduling guarantee.

### Use case B — no provider during initialization

StartFindService returns a discovery handle and remains registered. No proxy is bound and no available state is registered. The first later offer follows the same BindProxy/Subscribe/HandleOffer path on the discovery callback context. If DDSD is already connected, the successful registration can propagate immediately and forwarding becomes eligible. Otherwise it remains a retained logical state.

### Use case C — offer followed by withdrawal before DDSD connects

HandleStopOffer disables forwarding and marks the snapshot unavailable under publication_mutex. It temporarily clears ready_to_publish, releases the mutex, drains admitted forwarding, then sets ready_to_publish and registers false. The persistent connector remains enabled; logical state is registered as unavailable. A later connection sees current unavailability, not a queue of historical offers. Failed registrations remain pending and are retried subject to the attempt limit.

### Use case D — DDSD starts first

DDSD prepares its own resources and starts its binding server. Gatewayd follows the same four startup phases; there is no alternative configuration or proxy initialization path. Binding activation can immediately establish a connection, which is why callback targets must exist before Start. Link-up does not imply every service is offered; forwarding is evaluated independently for each entry.

### Failure and shutdown

Mandatory preparation, discovery startup or transport activation failure invokes RollbackStartup. Per-service discovery failures are logged and do not necessarily fail the process. Shutdown closes and drains transport ingress, shuts down local discovery and forwarding, calls remote shutdown, destroys managers before borrowed configuration/type data and releases transport resources. The source contains a concurrency TODO concerning synchronous native callbacks while publication_mutex is held; the design does not claim deadlock freedom or allocation-free middleware internals.


## Implementation navigation

These symbols are source navigation aids (including calls made by the component), not additional API guarantees.

- [`src/gatewayd/GatewayRuntime.cpp`](../../../src/gatewayd/GatewayRuntime.cpp): `GatewayRuntime::GatewayRuntime`, `GatewayRuntime::Create`, `GatewayRuntime::PrepareRuntimeStorage`, `SocomTransport::Create`, `GatewayRuntime::RegisterTransportCallbacks`, `GatewayRuntime::OnDdsdConnected`, `GatewayRuntime::OnDdsdDisconnected`, `GatewayRuntime::Start`, `GatewayRuntime::Shutdown`, `GatewayRuntime::RollbackStartup`.

## Startup

```mermaid
sequenceDiagram
    autonumber
    participant R as GatewayRuntime
    participant T as SOCom transport
    participant L as LocalServiceManager
    participant M as RemoteServiceManager
    participant A as mw::com discovery
    participant D as DDSD
    R->>T: PrepareStorage: resource table, binding, connectors
    R->>L: Initialize local instances and snapshots
    R->>M: Initialize persistent GenericSkeletons
    R->>T: Register callbacks
    R->>L: StartDiscovery
    L->>A: StartFindService
    A->>L: Existing offer (may be synchronous)
    L->>L: Bind proxy and subscribe events
    L->>T: SendAvailability: register current logical state
    R->>T: Start: enable persistent servers, activate binding, worker
    D->>T: Native heartbeat sequence progress (poll)
    D->>T: SOCom request token
    T->>D: Current snapshot with generation
    D->>T: ACK
    T->>R: Link-up callback on heartbeat establishment (independent of ACK)
```

[Editable PlantUML source](startup.puml)
