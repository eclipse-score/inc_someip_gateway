<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# Error handling

Construction and lifecycle APIs return `score::Result`; DDS adapter operations also expose `DdsStatus`. Main exits on invalid arguments, file/JSON/configuration errors, missing stack, runtime construction or startup failure. Writer creation can skip failed destinations, whereas reader creation propagates failure. Reader copy failure aborts the acquired sink. Failed runtime drain prevents safe destruction and the destructor terminates.

## Implementation references

- [`include/error/DdsGwError.h`](../../../include/error/DdsGwError.h)
- [`include/ddsd/dds/DdsStatus.h`](../../../include/ddsd/dds/DdsStatus.h)
- [`src/ddsd/main.cpp`](../../../src/ddsd/main.cpp)
- [`src/ddsd/DdsdRuntime.cpp`](../../../src/ddsd/DdsdRuntime.cpp)
- [`src/ddsd/DdsPublishService.cpp`](../../../src/ddsd/DdsPublishService.cpp)
- [`src/ddsd/DdsSubscribeService.cpp`](../../../src/ddsd/DdsSubscribeService.cpp)


## Implementation navigation

These symbols are source navigation aids (including calls made by the component), not additional API guarantees.

- [`src/ddsd/DdsdRuntime.cpp`](../../../src/ddsd/DdsdRuntime.cpp): `DdsdRuntime::Create`, `SocomTransport::Create`, `DdsPublishService::Create`, `DdsSubscribeService::Create`, `DdsdRuntime::Start`, `DdsdRuntime::StopAndDrain`.
