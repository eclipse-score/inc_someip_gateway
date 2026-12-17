<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# Restart architecture

Gatewayd connection monitoring and snapshot replay support local reconnection. DDSD liveliness handling propagates remote unavailability. DDSD forwards accepted availability changes to SOCom; application-facing handling is described separately in the Gatewayd design.

## Implementation references

- [`src/gatewayd/LocalServiceManager.cpp`](../../../src/gatewayd/LocalServiceManager.cpp)
- [`src/ddsd/admin/AdminTopicSubscriber.cpp`](../../../src/ddsd/admin/AdminTopicSubscriber.cpp)
