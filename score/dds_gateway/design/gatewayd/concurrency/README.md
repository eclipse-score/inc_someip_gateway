<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# Gatewayd execution contexts and lifetime

Runtime lifecycle calls are serialized by lifecycle_mutex_. Discovery callbacks are admitted through LifecycleGate; the manager relies on serialized mw::com discovery callbacks for access to structurally immutable registry entries. publication_mutex_ protects snapshot, connection and publication decisions. LocalServiceInstance has separate callback admission and forwarding admission; the latter uses forward_mutex_ and a condition variable to drain admitted sends. A StopOffer waits without holding publication_mutex_.

The native heartbeat polling worker is separate from the connection monitor and asynchronous data callbacks. The transport link callbacks and mw::com callbacks are distinct execution contexts. No dedicated Gatewayd event worker queue is established by the inspected ForwardSample path. Serialization and transport send execute in the sample callback. The source explicitly records a concurrency TODO: SendAvailability is called while publication_mutex_ is held and a synchronous link callback could attempt to reacquire it. This is a current code observation, not a proposed redesign or a guarantee of deadlock freedom.


## Source references

- [LocalServiceManager](../../../src/gatewayd/LocalServiceManager.cpp)
- [LocalServiceInstance](../../../src/gatewayd/LocalServiceInstance.cpp)
- [GatewayRuntime](../../../src/gatewayd/GatewayRuntime.cpp)


## Implementation navigation

These symbols are source navigation aids (including calls made by the component), not additional API guarantees.

- [`src/gatewayd/LocalServiceInstance.cpp`](../../../src/gatewayd/LocalServiceInstance.cpp): `Unistd::Default`, `DynamicSerializer::Serialize`, `CallbackState::TryEnter`, `CallbackState::Leave`, `CallbackState::Open`, `CallbackState::Close`, `CallbackState::WaitForDrain`, `CallbackState::Detach`, `CallbackAdmission::CallbackAdmission`, `CallbackAdmission::Owner`, `ForwardAdmission::ForwardAdmission`, `LocalServiceInstance::LocalServiceInstance`, `LocalServiceInstance::Initialize`, `LocalServiceInstance::BindProxy`, `LocalServiceInstance::Subscribe`, `LocalServiceInstance::EnableForwarding`, `LocalServiceInstance::DisableForwarding`, `LocalServiceInstance::DrainForwarding`.
