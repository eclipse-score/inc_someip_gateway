<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# Resource and memory management

Runtime owns stack, type registry, domain/topic maps, transport and service objects. SOCom storage is prepared before startup; application readers acquire transport sample buffers for serialized fragments. Native DDS serdata is released in the reader after copying. The writer uses native serdata construction; its internal allocation and ownership contract is not established by this repository alone. Shutdown must drain dispatch and ingress before destroying dependent contexts.

## Implementation references

- [`src/ddsd/DdsdRuntime.cpp`](../../../src/ddsd/DdsdRuntime.cpp)
- [`src/network/SocomTransport.cpp`](../../../src/network/SocomTransport.cpp)
- [`src/ddsd/adapter/cyclonedds/CycloneDdsDataReader.cpp`](../../../src/ddsd/adapter/cyclonedds/CycloneDdsDataReader.cpp)
- [`src/ddsd/adapter/cyclonedds/CycloneDdsDataWriter.cpp`](../../../src/ddsd/adapter/cyclonedds/CycloneDdsDataWriter.cpp)
