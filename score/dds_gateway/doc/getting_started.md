<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# Getting started

Build the daemons using [build instructions](build_and_execution.md). Start with the [single-event configuration](configuration/single_service_single_event.md), adapt the mw::com manifest and use a matching DDS subscriber. Check startup logs, local discovery and DDS topic matching. Do not use this snapshot to claim complete inbound mw::com delivery.

## Implementation references

- [`src/gatewayd/LocalServiceManager.cpp`](../src/gatewayd/LocalServiceManager.cpp)
- [`src/ddsd/main.cpp`](../src/ddsd/main.cpp)
