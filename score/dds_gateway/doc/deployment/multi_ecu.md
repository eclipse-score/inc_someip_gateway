# Multi ECU deployment

Use separate node provider IDs (20001 and 20002 for the current expected-provider convention). Map matching service/event identities to identical DDS topics and compatible types. Configure Admin Topics consistently on participating domains. Each ECU has its own local SOCom resources.

## Implementation references

- [`src/configparser/ConfigParser.cpp`](../../src/configparser/ConfigParser.cpp)
- [`src/ddsd/admin/AdminTopicBuilder.cpp`](../../src/ddsd/admin/AdminTopicBuilder.cpp)
