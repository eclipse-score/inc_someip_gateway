<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# Dynamic type system

The registry owns compiled dynamic types. The configuration stores datatype IDs rather than application-specific C++ types; route and event initialization resolves those IDs to IDataType. Type compilation computes native layout and CDR bounds before transport resources are prepared.

## Implementation references

- [`include/configparser/Config.h`](../../include/configparser/Config.h)
- [`src/types/TypeRegistryBuilder.cpp`](../../src/types/TypeRegistryBuilder.cpp)
- [`src/types/TypeCompiler.cpp`](../../src/types/TypeCompiler.cpp)

## Related documents

- [native memory layout](native_memory_layout.md)
- [type compiler](type_compiler.md)
- [type registry](type_registry.md)

### Class view

```mermaid
classDiagram
    direction TB
    class TypeRegistry {
        TypeRegistry()
        ~TypeRegistry()
        TypeRegistry()
        TypeRegistry()
        Add()
        Find()
        Size()
        MaxCdrSize()
        GetMaxCdrSize()
        types_
        max_cdr_size_
    }
    class TypeCompiler {
    }
    class CdrMemberLayout {
    }
    class DynamicMember {
    }
    class DynamicType {
        ~DynamicType()
        DynamicType()
        DynamicType()
        Id()
        Name()
        DdsTypeName()
        DefaultRepresentation()
        Alignment()
        SizeBounds()
        Members()
        id_
        name_
        dds_type_name_
        representation_
        alignment_
        members_
        bounds_
    }
    class DataTypeKind {
    }
    class DataRepresentation {
    }
    class TypeSizeBounds {
    }
    class IDataType {
        ~IDataType()
        Id()
        Name()
        DdsTypeName()
        DefaultRepresentation()
        Alignment()
        SizeBounds()
        DefaultSerializedSize()
    }
    IDataType <|-- DynamicType
    TypeRegistry *-- DynamicType : types_
```

[Editable PlantUML source](class_view.puml)

## Interface declaration references

The class view is derived from the supplied header declarations. Method names are shown without full signatures; consult the declarations for parameter types, access qualifiers and overloads. Ownership edges are shown for detected smart-pointer members; borrowed references are explained in the behavioural sections.

- [types/TypeRegistry.h](../../include/types/TypeRegistry.h)
- [types/TypeCompiler.h](../../include/types/TypeCompiler.h)
- [types/DynamicType.h](../../include/types/DynamicType.h)
- [types/IDataType.h](../../include/types/IDataType.h)


## Implementation navigation

These symbols are source navigation aids (including calls made by the component), not additional API guarantees.

- [`src/types/TypeRegistry.cpp`](../../src/types/TypeRegistry.cpp): `TypeRegistry::Add`, `TypeRegistry::Find`, `TypeRegistry::Size`, `TypeRegistry::MaxCdrSize`, `TypeRegistry::SetMaxCdrSize`.
- [`src/types/DynamicType.cpp`](../../src/types/DynamicType.cpp): `DynamicType::DynamicType`, `DynamicType::Id`, `DynamicType::Name`, `DynamicType::DdsTypeName`, `DynamicType::DefaultRepresentation`, `DynamicType::Alignment`, `DynamicType::SizeBounds`, `DynamicType::Members`.
- [`src/types/TypeCompiler.cpp`](../../src/types/TypeCompiler.cpp): `TypeCompiler::Compile`.
