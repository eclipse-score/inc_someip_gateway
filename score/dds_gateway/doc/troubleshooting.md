# Troubleshooting

No data: check instance specifier, event name, datatype, domain/topic, connector availability and IPC channel. No discovery: check explicit discovery enablement, admin topic per domain and expected provider. Unexpected stop offer: inspect domain liveliness changes. No inbound application data: inspect logical availability, token/generation synchronization, native subscriptions, GenericSkeleton offer and deserialization results.

## Implementation references

- [`src/configparser/ConfigParser.cpp`](../src/configparser/ConfigParser.cpp)
- [`src/network/SocomTransport.cpp`](../src/network/SocomTransport.cpp)
- [`src/ddsd/admin/AdminTopicSubscriber.cpp`](../src/ddsd/admin/AdminTopicSubscriber.cpp)
- [`src/gatewayd/RemoteServiceManager.cpp`](../src/gatewayd/RemoteServiceManager.cpp)
