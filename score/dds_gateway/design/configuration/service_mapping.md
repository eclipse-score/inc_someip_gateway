# Service and event mapping

`ServiceKey` is the service/instance pair. A route is identified by its service and event; `ProviderKey` adds provider identity. The parser creates local groups for mwcomToDdsRoutes and remote groups for ddsToMwcomRoutes. Event-level DDS endpoints override service-level endpoints. Remote provider identity is derived in code: local 20001 expects 20002; any other local ID expects 20001. It is not an independently configurable remote provider field in this snapshot.

## Implementation references

- [`src/configparser/ConfigParser.cpp`](../../src/configparser/ConfigParser.cpp)
- [`include/configparser/Config.h`](../../include/configparser/Config.h)
- [`include/types/GatewayTypes.h`](../../include/types/GatewayTypes.h)


## Implementation navigation

These symbols are source navigation aids (including calls made by the component), not additional API guarantees.

- [`src/configparser/ConfigParser.cpp`](../../src/configparser/ConfigParser.cpp): `ConfigParser::Parse`, `ConfigParser::ParseTransport`, `ConfigParser::ParseTypes`, `ConfigParser::ParseRoutes`, `ConfigParser::ParseExplicitServiceDiscovery`, `ConfigParser::BuildServiceGroups`, `ConfigParser::BuildTransportKeys`, `ConfigParser::Validate`, `ConfigParser::BuildCapacity`.
