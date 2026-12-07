# DDS Gateway software architectural design

The gateway separates mw::com-facing operations (Gatewayd) from DDS-facing operations (DDSD). SOCom is the local IPC boundary; DDS domains/topics are the network boundary. Configuration defines the mapping between these boundaries. This description records implemented architecture, not safety qualification or a guarantee of end-to-end delivery.

## Implementation references

- [`src/ddsd/DdsdRuntime.cpp`](../../src/ddsd/DdsdRuntime.cpp)
- [`src/gatewayd/GatewayRuntime.cpp`](../../src/gatewayd/GatewayRuntime.cpp)
- [`src/network/SocomTransport.cpp`](../../src/network/SocomTransport.cpp)
