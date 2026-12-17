<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# Runtime capacity

Parser counts local/remote services, events, routes, domains, route references, connectors and admin topics. BuildTypeRegistry adds datatype-derived native and XCDR1 maxima. SOCom independently computes each service pool: max CDR across its events; slot bytes = align8(12 + max CDR); slots = clamp(max event queue depth, min slots, max slots). Publisher region bytes = slots × slot bytes; consumer region is one byte. Aggregate budget is checked if nonzero.

## Implementation references

- [`src/configparser/ConfigParser.cpp`](../../src/configparser/ConfigParser.cpp)
- [`include/runtime/RuntimeCapacity.h`](../../include/runtime/RuntimeCapacity.h)
- [`src/types/TypeRegistryBuilder.cpp`](../../src/types/TypeRegistryBuilder.cpp)
- [`src/network/SocomTransport.cpp`](../../src/network/SocomTransport.cpp)


## Implementation navigation

These symbols are source navigation aids (including calls made by the component), not additional API guarantees.

- [`src/configparser/ConfigParser.cpp`](../../src/configparser/ConfigParser.cpp): `ConfigParser::Parse`, `ConfigParser::ParseTransport`, `ConfigParser::ParseTypes`, `ConfigParser::ParseRoutes`, `ConfigParser::ParseExplicitServiceDiscovery`, `ConfigParser::BuildServiceGroups`, `ConfigParser::BuildTransportKeys`, `ConfigParser::Validate`, `ConfigParser::BuildCapacity`.


## Capacity ownership and derivation

`RuntimeCapacity` is filled in two stages: ConfigParser derives counts of local/remote services and events, directional routes, unique domains, route references, incoming/outgoing connectors and Admin Topics. BuildTypeRegistry adds maximum native and serialized sample sizes. The structure is passed into runtime construction and is not a JSON configuration object. It is not a total memory budget and does not specify native DDS history allocation.

For example, two local services with two and one events yield two local service entries and three local event entries. If one event targets two DDS domains, route references exceed the number of events. A remote service with one event contributes one remote service and one remote event. The transport creates a resource for each service group, not each route reference. Its per-service slot size is calculated from the maximum compiled CDR bound among that group's events. A large event therefore determines the slot size even when other events are smaller. This is separate from the maximum native sample size used by native ABI validation.
