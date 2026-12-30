<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# Admin Topic wire format and QoS

The schema in `AdminTopicSchema.h` declares the following ordered members:

| Member | Type | Key |
|---|---|---|
| provider_id | uint16 | yes |
| service_id | uint16 | yes |
| instance_id | uint16 | yes |
| guid | bounded string (64) | no |
| state | uint8 | no |
| epoch | uint32 | no |

The builder configures reliable, transient-local, history depth 1 and automatic liveliness for topic, reader and writer. The codec manually encodes and decodes the CDR layout. Schema spelling is `maxLength` for the admin dynamic type; application `TypeCompiler` reads `max_length`. These paths must not be conflated.

## Implementation references

- [`include/ddsd/admin/AdminTopicSchema.h`](../../../include/ddsd/admin/AdminTopicSchema.h)
- [`src/ddsd/admin/AdminTopicBuilder.cpp`](../../../src/ddsd/admin/AdminTopicBuilder.cpp)
- [`src/ddsd/admin/AdminTopicCodec.cpp`](../../../src/ddsd/admin/AdminTopicCodec.cpp)


## Implementation navigation

These symbols are source navigation aids (including calls made by the component), not additional API guarantees.

- [`src/ddsd/admin/AdminTopicSubscriber.cpp`](../../../src/ddsd/admin/AdminTopicSubscriber.cpp): `ISocomControl::ResolveService`.
- [`src/ddsd/admin/AdminTopicPublisher.cpp`](../../../src/ddsd/admin/AdminTopicPublisher.cpp): `AdminTopicPublisher::AdminTopicPublisher`, `AdminTopicPublisher::NextEpochFor`, `AdminTopicPublisher::PublishAvailability`.


## Why this topic is separate from application topics

DDS endpoint discovery tells a participant that a compatible reader or writer exists. The gateway creates these endpoints from configuration, before the native provider necessarily offers. One service can have multiple events and each event can have a different topic. Deriving service availability from a single matched endpoint would confuse topology with application state. The Admin Topic carries the service-level boolean explicitly and is independent of whether any event has been sent.

Reliable delivery reduces loss of state updates; transient-local durability allows a late reader to obtain retained state from a live writer; keep-last depth one represents latest state per keyed instance rather than a history of offers. None of these policies means that a crashed writer can publish a final withdrawal. Liveliness is used for that case, with the current domain-wide sweep limitation. Resource limits and writer lifetime constrain retained state.

## Registry and filtering example

Suppose a sample for provider 20001, service 100, instance 1 arrives with epoch 42. The subscriber decodes it and remembers its key in the domain context. Update inserts or replaces the registry entry unless the epoch is strictly smaller than the stored epoch. An equal epoch is accepted, even if the boolean differs. Only after registry update does ApplyAndForward check the configured service and expected provider. Therefore unknown or unexpected keys may exist in the registry without being forwarded. A later epoch 41 is rejected. A synthetic crash epoch is subject to this same rule; wall-clock differences and multiple updates within a second are relevant. The registry does not establish a globally monotonic clock across processes.

When forwarding succeeds, SendAvailability has registered the current state locally; it does not establish that Gatewayd has already offered the native skeleton. The SOCom snapshot/ACK exchange is a separate stage. This distinction is essential for interpreting discovery logs.


## Why an Admin Topic is part of the architecture

DDS discovers participants and endpoints and establishes matching based on topic/type/QoS. In DDS Gateway, application readers and writers are prepared during DDSD initialization, independently of whether a local mw::com provider is currently offering. A matched DDS writer therefore does not imply that a specific application service instance is offered. The Admin Topic carries that application-level state explicitly and independently of event traffic. A service can be offered without sending an event, and can be withdrawn without deleting its DDS data writers.

A keyed topic is required because a single Admin writer can announce multiple services. The key separates the provider, service and instance. Reliable delivery supports state propagation; transient-local durability allows a late-joining reader to receive retained state while the writer exists; keep-last depth one retains the latest sample per instance. Resource limits constrain samples and instances based on configured service counts. Automatic liveliness allows detection of a lost writer even when it cannot send an explicit unavailable sample. It does not identify a specific service in the current domain-wide loss handler.

### Example: two services on one domain

A provider offers 100/1 and 100/2. Their Admin samples have distinct keys even if their application event types are identical. Withdrawing 100/1 explicitly updates only that key; 100/2 remains offered. A late-joining receiver can obtain retained state for both keys. In contrast, a negative writer-liveliness change causes the current receiver to sweep all known keys on that domain. Integrators must distinguish explicit keyed withdrawal from this domain-level failure reaction.

### Epoch interpretation

The publisher initializes an epoch base from system-clock seconds and adds a per-key sequence under a mutex. The registry rejects strictly lower epochs and accepts equal epochs. The synthetic unavailable update on liveliness loss uses current wall-clock seconds. This is not a persistent incarnation counter; clock skew, rapid restart and multiple updates within one second can affect acceptance. A positive liveliness change alone never offers a service. Recovery is driven by an accepted available sample.
