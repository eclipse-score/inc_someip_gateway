# Restart architecture

Gatewayd connection monitoring and snapshot replay support local reconnection. DDSD liveliness handling propagates remote unavailability. DDSD forwards accepted availability changes to SOCom; application-facing handling is described separately in the Gatewayd design.

## Implementation references

- [`src/gatewayd/LocalServiceManager.cpp`](../../../src/gatewayd/LocalServiceManager.cpp)
- [`src/ddsd/admin/AdminTopicSubscriber.cpp`](../../../src/ddsd/admin/AdminTopicSubscriber.cpp)
