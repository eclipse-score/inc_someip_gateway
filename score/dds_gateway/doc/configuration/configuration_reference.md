<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# Configuration reference

The gateway JSON config is distinct from the mw::com service instance manifest. Both must agree on the application-facing service and event deployment. The following example is constructed from the parser schema, derived from the current schema. It has not been executed against the parser.

```json
{
  "provider_id": 20001,
  "ipc": {
    "channel_name": "dds_gateway_ipc",
    "max_ipc_message_bytes": 32768,
    "min_slots_per_service": 2,
    "max_slots_per_service": 256
  },
  "dataTypes": [
    {
      "id": "Speed",
      "dds_type_name": "vehicle::Speed",
      "default_representation": "XCDR1",
      "typeDefinition": [
        {
          "name": "speed",
          "kind": "float32"
        }
      ]
    }
  ],
  "mwcomToDdsRoutes": [
    {
      "instance_specifier": "Vehicle/Speed",
      "service_id": 100,
      "instance_id": 1,
      "events": [
        {
          "event_id": 10,
          "event_name": "SpeedEvent",
          "data_type_id": "Speed",
          "queue_depth": 4,
          "dds_endpoint": {
            "domain_ids": [
              1
            ],
            "topic_name": "Speed"
          }
        }
      ]
    }
  ],
  "ddsToMwcomRoutes": [],
  "explicitServiceDiscovery": {
    "enabled": true,
    "admin_topics": [
      {
        "domain_id": 1,
        "admin_topic": "ServiceAvailability"
      }
    ]
  }
}
```

## Individual fields

### `provider_id`

**Type, requirement and default:** Required uint16, 1–65535.

Identifies the local provider in transport and Admin Topic keys. Current remote provider selection is derived from the local ID (20001 maps to 20002, otherwise 20001); this is not an arbitrary peer list.

Example value: `20001`.

### `ipc`

**Type, requirement and default:** Optional object.

Groups process-local transport settings. Omitting the object retains TransportConfig defaults.

Example value: `{}`.

### `ipc.channel_name`

**Type, requirement and default:** Optional string; dds_gateway_ipc.

Names the IPC channel. Empty strings and whitespace are rejected. Configure cooperating processes consistently.

Example value: `"dds_gateway_ipc"`.

### `ipc.max_ipc_message_bytes`

**Type, requirement and default:** Optional positive size; 32768.

Upper bound for framed IPC message including the gateway IPC header. It is not the DDS network MTU.

Example value: `32768`.

### `ipc.min_slots_per_service`

**Type, requirement and default:** Optional positive size; 2.

Lower bound on service-specific slot count. It must not exceed max_slots_per_service.

Example value: `2`.

### `ipc.max_slots_per_service`

**Type, requirement and default:** Optional positive size; 256.

Upper bound on service-specific slot count; constrains the resources derived from event depths.

Example value: `256`.

### `ipc.max_total_shm_bytes`

**Type, requirement and default:** Optional positive size; omitted = 0.

Aggregate shared memory budget. Omission disables the extra limit; explicit zero is rejected by the parser.

Example value: `1048576`.

### `dataTypes`

**Type, requirement and default:** Required array.

Defines the runtime types referenced by event routes. The parser checks uniqueness before compiling type definitions.

Example value: `[]`.

### `dataTypes[].id`

**Type, requirement and default:** Required nonempty string.

Internal type lookup key. Each event data_type_id must refer to one defined ID. Duplicate IDs are rejected.

Example value: `"Speed"`.

### `dataTypes[].dds_type_name`

**Type, requirement and default:** Required nonempty string.

Name used for DDS type registration; must be unique in the configured types. It is distinct from the internal ID.

Example value: `"vehicle::Speed"`.

### `dataTypes[].default_representation`

**Type, requirement and default:** Required string.

Parser accepts XCDR1 or XCDR2. The implemented dynamic serialization path is XCDR1; parser acceptance is not a guarantee of working XCDR2 serialization.

Example value: `"XCDR1"`.

### `dataTypes[].typeDefinition`

**Type, requirement and default:** Required nonempty array.

Ordered native structure members. Member order drives layout and serialization; it is not a map sorted by name.

Example value: `[{"name":"speed","kind":"float32"}]`.

### `typeDefinition[].name`

**Type, requirement and default:** Required nonempty string.

Member name must be unique within the type. Used in dynamic type construction.

Example value: `"speed"`.

### `typeDefinition[].kind`

**Type, requirement and default:** Required string.

Supported spellings: bool/boolean, int8/int8_t, uint8/uint8_t, int16/int16_t, uint16/uint16_t, int32/int32_t, uint32/uint32_t, int64/int64_t, uint64/uint64_t, float/float32, double/float64, string. Other kinds return Unsupported.

Example value: `"float32"`.

### `typeDefinition[].member_id`

**Type, requirement and default:** Optional uint32; member position.

DDS member identity. Explicit and implicit IDs share a uniqueness check; an explicit ID may collide with a later implicit index.

Example value: `0`.

### `typeDefinition[].max_length`

**Type, requirement and default:** Required for string only.

Positive size strictly below UINT32_MAX. Native storage is inline char[max_length+1]. Non-string members specifying this field are rejected. Member keys id, type_id and type are also rejected.

Example value: `32`.

### `mwcomToDdsRoutes`

**Type, requirement and default:** Optional array.

Defines local service instances consumed by Gatewayd and published by DDSD. At least one route across both directions is required.

Example value: `[]`.

### `ddsToMwcomRoutes`

**Type, requirement and default:** Optional array.

Defines DDS subscriptions and corresponding local service identities. DDSD receives and forwards serialized data; the remote Gatewayd delivery boundary is documented separately.

Example value: `[]`.

### `route.instance_specifier`

**Type, requirement and default:** Required nonempty string.

Identifies the mw::com deployment instance. Must match the application manifest; parser string validation is distinct from InstanceSpecifier::Create validation. Cannot be reused by different service keys within a direction.

Example value: `"Vehicle/Speed"`.

### `route.service_id`

**Type, requirement and default:** Required uint16.

Numeric service type identity, paired with instance_id. Parser checks uint16 conversion; it does not impose the provider nonzero rule here.

Example value: `100`.

### `route.instance_id`

**Type, requirement and default:** Required uint16.

Distinguishes instances of the same service. Each distinct instance has independent service grouping and IPC identity.

Example value: `1`.

### `route.events`

**Type, requirement and default:** Required nonempty array.

Each member becomes a flattened route with inherited service identity. Event grouping combines compatible route definitions.

Example value: `[]`.

### `event.event_id`

**Type, requirement and default:** Required uint16.

Event identity within a service instance. Repeated routes for the same event must agree on the mw::com endpoint, datatype and queue depth.

Example value: `10`.

### `event.event_name`

**Type, requirement and default:** Required nonempty string.

Name used to find a GenericProxy event. Duplicate event names in a service are rejected by grouping validation.

Example value: `"SpeedEvent"`.

### `event.data_type_id`

**Type, requirement and default:** Required nonempty string.

References dataTypes[].id. Unknown IDs are rejected. Reusing a DDS topic/domain with conflicting types is rejected.

Example value: `"Speed"`.

### `event.queue_depth`

**Type, requirement and default:** Optional uint32; 1.

Positive event sample depth. Used in local subscription and resource derivation; zero is rejected. It is not a generic DDS QoS override.

Example value: `4`.

### `dds_endpoint`

**Type, requirement and default:** Required at event or service level.

Event endpoint takes precedence over service-level fallback. The endpoint maps the event to a topic and domains.

Example value: `{"domain_ids":[1],"topic_name":"Speed"}`.

### `dds_endpoint.domain_ids`

**Type, requirement and default:** Required nonempty array of uint32.

No duplicates. Outgoing routes may fan out to multiple domains. Parser accepts uint32 IDs; vendor-specific domain restrictions are separate.

Example value: `[1,2]`.

### `dds_endpoint.topic_name`

**Type, requirement and default:** Required nonempty string.

DDS topic identity within each configured domain. Same domain/topic must use compatible configured datatype.

Example value: `"Speed"`.

### `explicitServiceDiscovery`

**Type, requirement and default:** Optional object.

Controls creation and use of application-level availability topics, separate from DDS endpoint discovery.

Example value: `{}`.

### `explicitServiceDiscovery.enabled`

**Type, requirement and default:** Optional boolean; false.

Enables explicit Admin Topic discovery. Every used route domain must have an Admin Topic when enabled.

Example value: `true`.

### `explicitServiceDiscovery.admin_topics`

**Type, requirement and default:** Optional array; required coverage when enabled.

Maps domains to Admin Topic names; duplicate domain entries rejected and entries sorted by domain ID.

Example value: `[{"domain_id":1,"admin_topic":"ServiceAvailability"}]`.

### `admin_topics[].domain_id`

**Type, requirement and default:** Required uint32.

Domain to which the Admin Topic belongs. Must be unique in this array.

Example value: `1`.

### `admin_topics[].admin_topic`

**Type, requirement and default:** String; nonempty when enabled.

Name of the availability topic. Both communicating DDSD instances must agree on the name and domain. Omission is permitted when discovery is disabled.

Example value: `"ServiceAvailability"`.

## Source references

- [ConfigParser.cpp](../../src/configparser/ConfigParser.cpp)
- [Config.h](../../include/configparser/Config.h)
- [TypeCompiler.cpp](../../src/types/TypeCompiler.cpp)
- [TransportConfig.h](../../include/network/TransportConfig.h)


## Validation stages and deployment implications

JSON parsing and type compilation are separate. A representation accepted by the parser is not necessarily supported by the serializer or transport. XCDR1 is the supported application representation. The transport validates the compiled bound and configured IPC message capacity, then checks the binding's subscription limit. The `min_slots_per_service` and `max_slots_per_service` values bound the derived subscription count, not the fixed provider pool of 20. A derived count above 20 is rejected even though the default maximum is 256. The aggregate SHM limit covers computed data publisher sample storage, not all control or native middleware allocations. Omit `max_total_shm_bytes` to retain the default zero (disabled); an explicitly supplied value must be positive.

Use the same ordered gateway configuration for both local daemons. The local provider ID is also used in both directions of the local IPC identity; the expected remote provider is derived separately for DDS discovery. On the other ECU reverse the relevant route direction, preserve the DDS topic/domain/type, and supply its own local provider ID. The mw::com manifest must match the service instance specifier, service/event identifiers and native sample layout. These deployment checks are not replaced by successful JSON parsing.
