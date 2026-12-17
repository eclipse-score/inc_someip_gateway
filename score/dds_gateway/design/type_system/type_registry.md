<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# Type registry

BuildTypeRegistry parses retained typeDefinition JSON, creates DynamicType objects and adds them to the registry. Lookup resolves event datatype IDs. It calculates local and remote maximum native and XCDR1 sizes and returns errors for missing types or compilation failures.

## Implementation references

- [`src/types/TypeRegistryBuilder.cpp`](../../src/types/TypeRegistryBuilder.cpp)
- [`src/types/TypeRegistry.cpp`](../../src/types/TypeRegistry.cpp)


## Implementation navigation

These symbols are source navigation aids (including calls made by the component), not additional API guarantees.

- [`src/types/TypeRegistry.cpp`](../../src/types/TypeRegistry.cpp): `TypeRegistry::Add`, `TypeRegistry::Find`, `TypeRegistry::Size`, `TypeRegistry::MaxCdrSize`, `TypeRegistry::SetMaxCdrSize`.
- [`src/types/DynamicType.cpp`](../../src/types/DynamicType.cpp): `DynamicType::DynamicType`, `DynamicType::Id`, `DynamicType::Name`, `DynamicType::DdsTypeName`, `DynamicType::DefaultRepresentation`, `DynamicType::Alignment`, `DynamicType::SizeBounds`, `DynamicType::Members`.
- [`src/types/TypeCompiler.cpp`](../../src/types/TypeCompiler.cpp): `TypeCompiler::Compile`.
