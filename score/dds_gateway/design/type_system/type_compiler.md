<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# Type compiler

The compiler supports bool/boolean, signed and unsigned 8/16/32/64-bit integers (including _t aliases), float/float32, double/float64 and bounded string. Members are processed in order, with unique member IDs and checked arithmetic. It computes native offsets and alignment and conservative XCDR1 bounds. Arrays and nested structures are not accepted by the shown ParseKind implementation.

## Implementation references

- [`src/types/TypeCompiler.cpp`](../../src/types/TypeCompiler.cpp)


## Implementation navigation

These symbols are source navigation aids (including calls made by the component), not additional API guarantees.

- [`src/types/TypeRegistry.cpp`](../../src/types/TypeRegistry.cpp): `TypeRegistry::Add`, `TypeRegistry::Find`, `TypeRegistry::Size`, `TypeRegistry::MaxCdrSize`, `TypeRegistry::SetMaxCdrSize`.
- [`src/types/DynamicType.cpp`](../../src/types/DynamicType.cpp): `DynamicType::DynamicType`, `DynamicType::Id`, `DynamicType::Name`, `DynamicType::DdsTypeName`, `DynamicType::DefaultRepresentation`, `DynamicType::Alignment`, `DynamicType::SizeBounds`, `DynamicType::Members`.
- [`src/types/TypeCompiler.cpp`](../../src/types/TypeCompiler.cpp): `TypeCompiler::Compile`.
