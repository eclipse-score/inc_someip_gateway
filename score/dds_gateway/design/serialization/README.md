<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# Dynamic serialization

DynamicSerializer converts native layout to serialized CDR and back using compiled member metadata. Gatewayd uses this functionality; DDSD forwards serialized bytes without native application decoding. The current compiled type bounds support XCDR1 only.

## Implementation references

- [`src/serialization/DynamicSerializer.cpp`](../../src/serialization/DynamicSerializer.cpp)
- [`src/types/TypeCompiler.cpp`](../../src/types/TypeCompiler.cpp)
- [`include/gatewayd/serialization/DynamicSerializer.h`](../../include/gatewayd/serialization/DynamicSerializer.h)

## Related documents

- [serialized size calculation](serialized_size_calculation.md)
- [xcdr1](xcdr1.md)

### Class view

```mermaid
classDiagram
    direction TB
    class DynamicSerializer {
        Deserialize()
    }
    class ISerializer {
        ~ISerializer()
        serialize()
    }
    class IDeserializer {
        ~IDeserializer()
        deserialize()
    }
```

[Editable PlantUML source](class_view.puml)

## Interface declaration references

The class view is derived from the supplied header declarations. Method names are shown without full signatures; consult the declarations for parameter types, access qualifiers and overloads. Ownership edges are shown for detected smart-pointer members; borrowed references are explained in the behavioural sections.

- [gatewayd/serialization/DynamicSerializer.h](../../include/gatewayd/serialization/DynamicSerializer.h)
- [gatewayd/serialization/ISerializer.h](../../include/gatewayd/serialization/ISerializer.h)


## Implementation navigation

These symbols are source navigation aids (including calls made by the component), not additional API guarantees.

- [`src/serialization/DynamicSerializer.cpp`](../../src/serialization/DynamicSerializer.cpp): `DynamicSerializer::Serialize`, `DynamicSerializer::Deserialize`.
