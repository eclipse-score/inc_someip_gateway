<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# Build and execution

From repository root:

```sh
bazel build //score/dds_gateway/src/ddsd:ddsd //score/dds_gateway/src/gatewayd:gatewayd
bazel-bin/score/dds_gateway/src/ddsd/ddsd gateway.json
bazel-bin/score/dds_gateway/src/gatewayd/gatewayd gateway.json mw_com_config.json
```
Run daemons in separate terminals. DDSD requires exactly one configuration argument; Gatewayd accepts an optional mw::com manifest (otherwise default ./etc/mw_com_config.json). Stop with SIGINT or SIGTERM. Commands are derived from BUILD and main sources, not executed here.

## Implementation references

- [`src/ddsd/BUILD`](../src/ddsd/BUILD)
- [`src/gatewayd/BUILD`](../src/gatewayd/BUILD)
- [`src/ddsd/main.cpp`](../src/ddsd/main.cpp)
- [`src/gatewayd/main.cpp`](../src/gatewayd/main.cpp)
