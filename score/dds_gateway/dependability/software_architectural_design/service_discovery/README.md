# Service discovery architecture

Local mw::com discovery is propagated via SOCom availability and DDS Admin Topics. Remote announcements are validated and forwarded; liveliness loss triggers a domain-wide sweep.

## Implementation references

- [`src/ddsd/DdsdRuntime.cpp`](../../../src/ddsd/DdsdRuntime.cpp)
- [`src/ddsd/admin/AdminTopicSubscriber.cpp`](../../../src/ddsd/admin/AdminTopicSubscriber.cpp)
