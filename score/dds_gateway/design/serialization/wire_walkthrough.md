<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->



# Native layout and XCDR1 walkthrough

## Motivation

Native application layout is chosen for the local C++ ABI. DDS CDR layout is chosen for interoperable network representation. Padding, byte order and bounded strings cannot be assumed identical. Gatewayd compiles a type description and performs conversion at the boundary; DDSD forwards serialized bytes.

## Example: uint8 followed by uint32

Assume a trivial native structure with an 8-bit status and a 32-bit value, with the value aligned to four bytes. For little-endian XCDR1, status 2 and value 0x11223344 can be represented as the four-byte encapsulation `00 01 00 00`, followed by body `02 00 00 00 44 33 22 11`. The three body padding bytes align the second member relative to the body start. This is an illustrative encoding, not an assertion about a particular generated application type. The compiler's maximum bound may include conservative alignment padding. Actual serialized length and maximum bound are distinct.

A transport slot additionally reserves the 16-byte native IPC header before the encapsulation. That header is stripped before DDS publication. The receiving DDSD copies the serialized DDS sample into a local transport slot and supplies its own transport header. The receiving Gatewayd uses the compiled native offsets, not the sender's native padding, to populate its local skeleton sample.

## Validation before mutation

Deserialize checks null pointers, dynamic type, supported XCDR1 representation, CDR size and native capacity. It validates the encapsulation and byte order. DecodePass first validates the complete CDR including trailing padding without modifying native storage. On success the destination is zeroed and a second pass decodes values. This clears unused inline string storage. The two-pass design trades extra traversal for rejecting malformed data before writing the destination. It assumes the borrowed input remains stable throughout both passes. The caller only sends the native sample on successful decoding.

See [serializer](../../src/serialization/DynamicSerializer.cpp), [type compiler](../../src/types/TypeCompiler.cpp) and [native layout](../type_system/native_memory_layout.md).
