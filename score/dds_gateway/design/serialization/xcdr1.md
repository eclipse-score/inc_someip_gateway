<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# XCDR1 representation

The serialized buffer includes a four-byte encapsulation header. Members are encoded using CDR alignment and byte order; bounded strings are length-prefixed and include a terminating zero. Native inline string bounds are checked. The CDR representation is distinct from native padding and from the SOCom IPC header.

## Implementation references

- [`src/serialization/DynamicSerializer.cpp`](../../src/serialization/DynamicSerializer.cpp)
- [`src/types/TypeCompiler.cpp`](../../src/types/TypeCompiler.cpp)


## Implementation navigation

These symbols are source navigation aids (including calls made by the component), not additional API guarantees.

- [`src/serialization/DynamicSerializer.cpp`](../../src/serialization/DynamicSerializer.cpp): `DynamicSerializer::Serialize`, `DynamicSerializer::Deserialize`.


## Worked native and wire layout

Consider fields `uint8 status`, `uint32 counter`, and `string label` with max_length 5. Under the compiler's scalar alignment rules, status is at native offset 0, counter at offset 4 and label at offset 8 with six bytes of inline storage. The native struct size rounds to 16 bytes at alignment four. The CDR body starts after its four-byte encapsulation; status occupies body offset 0, counter starts at offset 4, and the string length starts at offset 8. For label `AB`, the encoded length is 3 including the terminator; the bytes occupy offsets 12–14. One trailing padding byte rounds the body to 16 bytes, for 20 bytes total. The configured maximum bound is conservative and may be larger than this actual sample.

The decoder checks the encapsulation identifier and options, selects wire byte order, validates the complete input without modifying the destination, clears the native destination, then performs a second decoding pass. A malformed string length, missing terminator, invalid boolean, insufficient native capacity or invalid trailing padding is rejected. This design assumes a trivial native layout with inline bounded strings, not C++ `std::string` objects. Matching field names alone does not establish ABI compatibility.
