<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->



# From deployment configuration to runtime topology

## Why there are two configurations

The mw::com manifest describes native application deployment, including the instance specifier and event metadata. The gateway JSON describes the bridge: which application event is mapped to which DDS topic, how its native representation is compiled and how IPC resources are sized. Neither file alone describes the full communication path. A valid JSON document can still be incompatible with the native application or the peer DDS type.

## Walkthrough

For a service 100/1 with event 10 and datatype Speed, the service group identifies the application instance specifier and direction. The event references a datatype by ID; the datatype defines ordered members and DDS type name. The endpoint specifies domain IDs and topic name. The parser normalizes these into routes and service groups. The type registry compiles native offsets and serialized bounds. Runtime capacity is derived from the normalized configuration. The transport prepares one resource for the service and caches each event's maximum serialized size. Gatewayd local manager resolves the transport index and prepares a local instance; remote manager creates skeletons for receive groups. DDSD topology creates participants and topics; publishing and subscription services create the corresponding writers and readers. Explicit discovery adds Admin Topic entities for the configured domains.

## Validation stages

| Stage | Example of failure | Why it matters |
|---|---|---|
| JSON parsing | missing required key or wrong JSON type | no normalized deployment |
| Route validation | conflicting type for a domain/topic | incompatible DDS topic construction |
| Type compilation | unsupported member kind or representation | no safe native/wire layout |
| Transport preparation | largest CDR plus header exceeds IPC limit | no sufficiently large slot |
| Native service initialization | incompatible instance specifier or event metadata | cannot bind or offer native service |
| DDS entity creation | backend rejects type or endpoint | configured path cannot communicate |
| Runtime synchronization | peer does not acknowledge current generation | data remains inadmissible |

The [field reference](../../doc/configuration/configuration_reference.md) defines individual keys. Do not infer that every JSON file under etc is current: older flat route examples coexist with the hierarchical parser schema. Use the parser as authority. Queue depth affects DDS history and transport subscription sizing; it does not change the fixed 20-slot native provider pool. The maximum IPC message includes the 16-byte transport header; the DDS network sample does not include that header.

## Deployment review

Check both ECUs for matching topic/domain and DDS type, matching service/event identities, native layout compatibility, provider identity derivation, and Admin Topic mapping. Check the two processes on each ECU for consistent ordered configuration and channel name. A change to datatype bounds can affect transport capacity even if no route identity changes. A change to queue depth can exceed the native subscription limit after clamping. A change to a service instance is a deployment change, not a new offer generation.
