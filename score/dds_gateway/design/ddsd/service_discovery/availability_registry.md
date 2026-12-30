<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# Availability registry

`ServiceAvailabilityRegistry` starts empty and protects its map with a mutex. Entries are keyed by `AdminTopicKey` (provider, service, instance). `Update` rejects stale epochs; `Get` returns an optional state. The subscriber checks the expected provider before forwarding availability. The liveliness callback sweeps known keys on the affected domain when alive writer count decreases; it does not identify the specific failed writer.

## Implementation references

- [`src/ddsd/admin/DdsServiceAvailabilityRegistry.cpp`](../../../src/ddsd/admin/DdsServiceAvailabilityRegistry.cpp)
- [`src/ddsd/admin/AdminTopicSubscriber.cpp`](../../../src/ddsd/admin/AdminTopicSubscriber.cpp)

## Update semantics
Initialize clears the map; it does not insert configured services as unavailable. Update locks the map and compares the incoming epoch with the stored epoch. A strictly smaller epoch is rejected. Equal epochs are accepted, including state changes. Get returns an optional state; absence is distinct from an explicit unavailable entry. Size returns the number of tracked keys under the same mutex. The registry is not the SOCom connector table. The subscriber applies registry updates before checking whether the key maps to a configured remote service and expected provider. Consequently a tracked key need not correspond to an offered local connector.

| Stored epoch | Incoming epoch | Outcome |
|---|---|---|
| absent | 10 | insert |
| 10 | 9 | reject |
| 10 | 10 | replace state |
| 10 | 11 | replace state and epoch |


## Implementation navigation

These symbols are source navigation aids (including calls made by the component), not additional API guarantees.

- [`src/ddsd/admin/AdminTopicSubscriber.cpp`](../../../src/ddsd/admin/AdminTopicSubscriber.cpp): `ISocomControl::ResolveService`.
- [`src/ddsd/admin/AdminTopicPublisher.cpp`](../../../src/ddsd/admin/AdminTopicPublisher.cpp): `AdminTopicPublisher::AdminTopicPublisher`, `AdminTopicPublisher::NextEpochFor`, `AdminTopicPublisher::PublishAvailability`.
