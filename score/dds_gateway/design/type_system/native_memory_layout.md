<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# Native memory layout

Scalar members use native size/alignment; each offset is aligned before placing the member. The structure size is rounded to maximum native alignment. A bounded string occupies inline char[max_length + 1], not a std::string object. For example uint8 followed by uint32 has offsets 0 and 4, and total size 8 on the layout used by the compiler.

## Implementation references

- [`src/types/TypeCompiler.cpp`](../../src/types/TypeCompiler.cpp)
- [`src/serialization/DynamicSerializer.cpp`](../../src/serialization/DynamicSerializer.cpp)


## Implementation navigation

These symbols are source navigation aids (including calls made by the component), not additional API guarantees.

- [`src/types/TypeRegistry.cpp`](../../src/types/TypeRegistry.cpp): `TypeRegistry::Add`, `TypeRegistry::Find`, `TypeRegistry::Size`, `TypeRegistry::MaxCdrSize`, `TypeRegistry::SetMaxCdrSize`.
- [`src/types/DynamicType.cpp`](../../src/types/DynamicType.cpp): `DynamicType::DynamicType`, `DynamicType::Id`, `DynamicType::Name`, `DynamicType::DdsTypeName`, `DynamicType::DefaultRepresentation`, `DynamicType::Alignment`, `DynamicType::SizeBounds`, `DynamicType::Members`.
- [`src/types/TypeCompiler.cpp`](../../src/types/TypeCompiler.cpp): `TypeCompiler::Compile`.
