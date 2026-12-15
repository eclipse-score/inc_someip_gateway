<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# Deployment

Use matching gateway JSON for both local processes and a matching mw::com manifest for Gatewayd. DDS peers must agree on topic, domain and wire datatype. See single ECU and multi ECU notes; deployment commands are not runtime validated.

## Implementation references

- [`src/configparser/ConfigParser.cpp`](../../src/configparser/ConfigParser.cpp)
- [`src/gatewayd/main.cpp`](../../src/gatewayd/main.cpp)

## Related documents

- [docker deployment](docker_deployment.md)
- [multi ecu](multi_ecu.md)
- [single ecu](single_ecu.md)

## Target platforms

Linux and QNX are target platforms. The supplied examples describe Linux deployment; QNX-specific startup, shared-memory permissions and toolchain validation are not established by the supplied implementation evidence.
