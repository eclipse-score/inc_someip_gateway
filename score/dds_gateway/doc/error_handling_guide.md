<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# Error handling guide

If startup fails, inspect the first reported configuration, datatype, stack, entity or transport error. Correct the source configuration before restarting. A writer creation error can leave partial domain fanout; check each destination. Shutdown errors are distinct from startup errors.

## Implementation references

- [`src/ddsd/main.cpp`](../src/ddsd/main.cpp)
- [`src/ddsd/DdsdRuntime.cpp`](../src/ddsd/DdsdRuntime.cpp)
- [`src/ddsd/DdsPublishService.cpp`](../src/ddsd/DdsPublishService.cpp)
