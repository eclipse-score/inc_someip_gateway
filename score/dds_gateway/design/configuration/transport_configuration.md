<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# IPC configuration

Optional ipc object sets channel_name (dds_gateway_ipc), max_ipc_message_bytes (32768), min_slots_per_service (2), max_slots_per_service (256) and max_total_shm_bytes (0 by omission). Explicit numeric values must be positive; channel names must be nonempty without whitespace. Minimum slots cannot exceed maximum. Legacy global slot_size, slot_count and explicit SHM paths are not consumed by this parser.

The two native heartbeat deployments are registered automatically during transport preparation; no additional JSON fields are required. The fixed service IDs and timing are described in [heartbeat design](../socom_transport/connection_management.md).

## Implementation references

- [`src/configparser/ConfigParser.cpp`](../../src/configparser/ConfigParser.cpp)
- [`include/network/TransportConfig.h`](../../include/network/TransportConfig.h)
- [`src/network/SocomTransport.cpp`](../../src/network/SocomTransport.cpp)


## Implementation navigation

These symbols are source navigation aids (including calls made by the component), not additional API guarantees.

- [`src/configparser/ConfigParser.cpp`](../../src/configparser/ConfigParser.cpp): `ConfigParser::Parse`, `ConfigParser::ParseTransport`, `ConfigParser::ParseTypes`, `ConfigParser::ParseRoutes`, `ConfigParser::ParseExplicitServiceDiscovery`, `ConfigParser::BuildServiceGroups`, `ConfigParser::BuildTransportKeys`, `ConfigParser::Validate`, `ConfigParser::BuildCapacity`.
