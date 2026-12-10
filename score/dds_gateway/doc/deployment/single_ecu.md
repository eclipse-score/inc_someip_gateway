# Single ECU deployment

Run Gatewayd and DDSD in separate processes with matching local IPC configuration. A local DDS subscriber can observe outbound DDS data if topic and domain match. This is distinct from a complete two-way application integration.

## Implementation references

- [`src/network/SocomTransport.cpp`](../../src/network/SocomTransport.cpp)
- [`src/ddsd/main.cpp`](../../src/ddsd/main.cpp)
