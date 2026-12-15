<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# Configuration validation

Parsing rejects missing required fields, wrong JSON types, empty event/domain lists, zero queue depth, duplicate domain IDs and invalid provider IDs. Validation checks route datatype references, group consistency, domain coverage and conflicting datatype IDs on the same domain/topic. Type compilation and storage preparation perform additional bounds checks; successful JSON parsing is not sufficient for successful startup.

## Implementation references

- [`src/configparser/ConfigParser.cpp`](../../src/configparser/ConfigParser.cpp)
- [`src/types/TypeCompiler.cpp`](../../src/types/TypeCompiler.cpp)
- [`src/network/SocomTransport.cpp`](../../src/network/SocomTransport.cpp)


## Implementation navigation

These symbols are source navigation aids (including calls made by the component), not additional API guarantees.

- [`src/configparser/ConfigParser.cpp`](../../src/configparser/ConfigParser.cpp): `ConfigParser::Parse`, `ConfigParser::ParseTransport`, `ConfigParser::ParseTypes`, `ConfigParser::ParseRoutes`, `ConfigParser::ParseExplicitServiceDiscovery`, `ConfigParser::BuildServiceGroups`, `ConfigParser::BuildTransportKeys`, `ConfigParser::Validate`, `ConfigParser::BuildCapacity`.
