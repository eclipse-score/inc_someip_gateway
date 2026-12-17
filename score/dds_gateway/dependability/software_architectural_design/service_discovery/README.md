<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# Service discovery architecture

Local mw::com discovery is propagated via SOCom availability and DDS Admin Topics. Remote announcements are validated and forwarded; liveliness loss triggers a domain-wide sweep.

## Implementation references

- [`src/ddsd/DdsdRuntime.cpp`](../../../src/ddsd/DdsdRuntime.cpp)
- [`src/ddsd/admin/AdminTopicSubscriber.cpp`](../../../src/ddsd/admin/AdminTopicSubscriber.cpp)
