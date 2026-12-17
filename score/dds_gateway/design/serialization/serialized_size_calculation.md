<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# Serialized size calculation

TypeCompiler accumulates conservative per-member alignment and payload bounds with checked arithmetic, rounds the body bound to four bytes and adds the encapsulation header. This is a maximum, not the actual length of every sample. SOCom uses the maximum across service events to size slots.

## Implementation references

- [`src/types/TypeCompiler.cpp`](../../src/types/TypeCompiler.cpp)
- [`src/network/SocomTransport.cpp`](../../src/network/SocomTransport.cpp)


## Implementation navigation

These symbols are source navigation aids (including calls made by the component), not additional API guarantees.

- [`src/serialization/DynamicSerializer.cpp`](../../src/serialization/DynamicSerializer.cpp): `DynamicSerializer::Serialize`, `DynamicSerializer::Deserialize`.
