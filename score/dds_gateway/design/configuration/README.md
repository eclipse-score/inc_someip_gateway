<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# Configuration design

Both daemons consume the gateway JSON configuration. `ConfigParser` produces `ParsedGatewayConfiguration` containing `ParsedConfig` and `RuntimeCapacity`. Routes are flattened from service/event entries, grouped by service key, validated and counted. Type compilation is a separate stage. Gatewayd additionally uses the mw::com manifest. Read the [parameter reference](../../doc/configuration/configuration_reference.md) for JSON syntax.

## Implementation references

- [`src/configparser/ConfigParser.cpp`](../../src/configparser/ConfigParser.cpp)
- [`include/configparser/Config.h`](../../include/configparser/Config.h)
- [`src/types/TypeRegistryBuilder.cpp`](../../src/types/TypeRegistryBuilder.cpp)

## Related documents

- [configuration validation](configuration_validation.md)
- [data types](data_types.md)
- [dds configuration](dds_configuration.md)
- [runtime capacity](runtime_capacity.md)
- [service mapping](service_mapping.md)
- [transport configuration](transport_configuration.md)

### Class view

```mermaid
classDiagram
    direction TB
    class DdsEndpoint {
    }
    class MwcomEndpoint {
    }
    class AdminTopicInfo {
    }
    class ExplicitServiceDiscoveryConfig {
    }
    class RouteInfo {
    }
    class EventGroup {
    }
    class ServiceGroup {
    }
    class TypeDefinition {
    }
    class TypeSizing {
    }
    class ParsedConfig {
    }
    class ParsedGatewayConfiguration {
    }
    class ConfigParser {
        Parse()
        ParseTransport()
        ParseTypes()
        ParseRoutes()
        ParseExplicitServiceDiscovery()
        BuildServiceGroups()
        BuildTransportKeys()
        Validate()
        BuildCapacity()
    }
    class RuntimeCapacity {
    }
    class SdKey {
    }
    class TransportRole {
    }
    class TransportConfig {
    }
    class TransportDirection {
    }
```

[Editable PlantUML source](class_view.puml)

## Interface declaration references

The class view is derived from the supplied header declarations. Method names are shown without full signatures; consult the declarations for parameter types, access qualifiers and overloads. Ownership edges are shown for detected smart-pointer members; borrowed references are explained in the behavioural sections.

- [configparser/Config.h](../../include/configparser/Config.h)
- [configparser/ConfigParser.h](../../include/configparser/ConfigParser.h)
- [runtime/RuntimeCapacity.h](../../include/runtime/RuntimeCapacity.h)
- [network/TransportConfig.h](../../include/network/TransportConfig.h)


## Configuration concept

A service type describes the shape of communication; an instance identifies a deployed provider; an event identifies a data stream within that instance. DDS domains and topics describe the network deployment, not the native mw::com ABI. The JSON connects these concepts explicitly so that neither daemon needs application-specific routing code.

The parser flattens each service's events into RouteInfo entries. It collects the unique domains, builds service and event groups and transport keys, compiles types and derives capacity. The same service/event can map to multiple outgoing domains without requiring Gatewayd to serialize multiple copies. The event-level DDS endpoint overrides a service-level default. The mw::com manifest remains a separate configuration input.

See the [complete field-by-field reference](../../doc/configuration/configuration_reference.md) for mandatory fields, defaults, validation, accepted kinds and a complete JSON example. The parser, compiler and DDS adapter are separate validation boundaries: successful JSON parsing alone does not prove that a native ABI or DDS deployment is compatible.


## Implementation navigation

These symbols are source navigation aids (including calls made by the component), not additional API guarantees.

- [`src/configparser/ConfigParser.cpp`](../../src/configparser/ConfigParser.cpp): `ConfigParser::Parse`, `ConfigParser::ParseTransport`, `ConfigParser::ParseTypes`, `ConfigParser::ParseRoutes`, `ConfigParser::ParseExplicitServiceDiscovery`, `ConfigParser::BuildServiceGroups`, `ConfigParser::BuildTransportKeys`, `ConfigParser::Validate`, `ConfigParser::BuildCapacity`.
