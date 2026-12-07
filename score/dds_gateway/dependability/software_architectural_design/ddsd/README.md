# DDSD architecture

DDSD owns network-facing DDS entities, explicit discovery and serialized forwarding. Runtime coordinates construction and lifecycle; the adapter isolates native DDS APIs.

## Implementation references

- [`src/ddsd/DdsdRuntime.cpp`](../../../src/ddsd/DdsdRuntime.cpp)
