<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# Single ECU deployment

Run Gatewayd and DDSD in separate processes with matching local IPC configuration. A local DDS subscriber can observe outbound DDS data if topic and domain match. This is distinct from a complete two-way application integration.

## Implementation references

- [`src/network/SocomTransport.cpp`](../../src/network/SocomTransport.cpp)
- [`src/ddsd/main.cpp`](../../src/ddsd/main.cpp)
