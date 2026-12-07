# Getting started

Build the daemons using [build instructions](build_and_execution.md). Start with the [single-event configuration](configuration/single_service_single_event.md), adapt the mw::com manifest and use a matching DDS subscriber. Check startup logs, local discovery and DDS topic matching. Do not use this snapshot to claim complete inbound mw::com delivery.

## Implementation references

- [`src/gatewayd/LocalServiceManager.cpp`](../src/gatewayd/LocalServiceManager.cpp)
- [`src/ddsd/main.cpp`](../src/ddsd/main.cpp)
