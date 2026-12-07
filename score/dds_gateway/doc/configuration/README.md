# Configuring the gateway

Choose node provider identity, define application types, map service instances and events to DDS endpoints, configure IPC if defaults are unsuitable and enable explicit discovery when needed. Both daemons on one node should use matching gateway configuration. The mw::com manifest must separately match instance specifiers and event names. Examples below are source-derived JSON, not executed integration tests.

## Implementation references

- [`src/configparser/ConfigParser.cpp`](../../src/configparser/ConfigParser.cpp)
- [`src/gatewayd/main.cpp`](../../src/gatewayd/main.cpp)

## Related documents

- [configuration reference](configuration_reference.md)
- [data type examples](data_type_examples.md)
- [multiple domains](multiple_domains.md)
- [multiple instances](multiple_instances.md)
- [multiple services](multiple_services.md)
- [service discovery](service_discovery.md)
- [single service multiple events](single_service_multiple_events.md)
- [single service single event](single_service_single_event.md)
