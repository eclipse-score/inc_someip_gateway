<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# Datatype configuration

Each dataTypes entry requires id, dds_type_name, default_representation and a nonempty typeDefinition list. IDs and DDS names must be unique. The parser accepts XCDR1 and XCDR2, but the compiler reports XCDR2 unsupported. Use XCDR1 for application examples. Each member has name and kind; optional member_id must be unique. Strings use max_length in the application compiler.

## Implementation references

- [`src/configparser/ConfigParser.cpp`](../../src/configparser/ConfigParser.cpp)
- [`src/types/TypeCompiler.cpp`](../../src/types/TypeCompiler.cpp)
- [`include/configparser/Config.h`](../../include/configparser/Config.h)


## Implementation navigation

These symbols are source navigation aids (including calls made by the component), not additional API guarantees.

- [`src/configparser/ConfigParser.cpp`](../../src/configparser/ConfigParser.cpp): `ConfigParser::Parse`, `ConfigParser::ParseTransport`, `ConfigParser::ParseTypes`, `ConfigParser::ParseRoutes`, `ConfigParser::ParseExplicitServiceDiscovery`, `ConfigParser::BuildServiceGroups`, `ConfigParser::BuildTransportKeys`, `ConfigParser::Validate`, `ConfigParser::BuildCapacity`.
