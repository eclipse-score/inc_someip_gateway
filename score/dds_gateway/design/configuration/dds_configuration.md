<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# DDS endpoint configuration

`dds_endpoint` contains a nonempty list of unique uint32 domain_ids and a nonempty topic_name. Receive routes use one domain; transmit routes may use multiple. Application writer QoS comes from DataWriterConfig defaults; reader history depth is set from queue_depth. Admin Topic QoS is configured in code, not a general JSON QoS object. Enabled explicit discovery requires an admin topic for each used domain.

## Implementation references

- [`src/configparser/ConfigParser.cpp`](../../src/configparser/ConfigParser.cpp)
- [`src/ddsd/DdsdTopology.cpp`](../../src/ddsd/DdsdTopology.cpp)
- [`src/ddsd/DdsPublishService.cpp`](../../src/ddsd/DdsPublishService.cpp)
- [`src/ddsd/DdsSubscribeService.cpp`](../../src/ddsd/DdsSubscribeService.cpp)
- [`src/ddsd/admin/AdminTopicBuilder.cpp`](../../src/ddsd/admin/AdminTopicBuilder.cpp)


## Implementation navigation

These symbols are source navigation aids (including calls made by the component), not additional API guarantees.

- [`src/configparser/ConfigParser.cpp`](../../src/configparser/ConfigParser.cpp): `ConfigParser::Parse`, `ConfigParser::ParseTransport`, `ConfigParser::ParseTypes`, `ConfigParser::ParseRoutes`, `ConfigParser::ParseExplicitServiceDiscovery`, `ConfigParser::BuildServiceGroups`, `ConfigParser::BuildTransportKeys`, `ConfigParser::Validate`, `ConfigParser::BuildCapacity`.
