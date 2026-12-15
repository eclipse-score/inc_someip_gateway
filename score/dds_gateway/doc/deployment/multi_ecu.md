<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# Multi ECU deployment

Use separate node provider IDs (20001 and 20002 for the current expected-provider convention). Map matching service/event identities to identical DDS topics and compatible types. Configure Admin Topics consistently on participating domains. Each ECU has its own local SOCom resources.

## Implementation references

- [`src/configparser/ConfigParser.cpp`](../../src/configparser/ConfigParser.cpp)
- [`src/ddsd/admin/AdminTopicBuilder.cpp`](../../src/ddsd/admin/AdminTopicBuilder.cpp)
