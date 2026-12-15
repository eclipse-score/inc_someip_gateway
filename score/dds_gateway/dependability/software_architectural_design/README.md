<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# DDS Gateway software architectural design

The gateway separates mw::com-facing operations (Gatewayd) from DDS-facing operations (DDSD). SOCom is the local IPC boundary; DDS domains/topics are the network boundary. Configuration defines the mapping between these boundaries. This description records implemented architecture, not safety qualification or a guarantee of end-to-end delivery.

## Implementation references

- [`src/ddsd/DdsdRuntime.cpp`](../../src/ddsd/DdsdRuntime.cpp)
- [`src/gatewayd/GatewayRuntime.cpp`](../../src/gatewayd/GatewayRuntime.cpp)
- [`src/network/SocomTransport.cpp`](../../src/network/SocomTransport.cpp)
