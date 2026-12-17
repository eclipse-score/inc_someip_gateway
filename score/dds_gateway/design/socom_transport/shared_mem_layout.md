<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# Shared memory layout and capacity

Each configured service has one native data event and one resource entry containing all application event IDs and their individual maximum CDR sizes. For a service with maximum CDR bound M and maximum configured queue depth Q:

- message bytes = 16 + M; reject if above max_ipc_message_bytes.
- slot bytes = align_up(message bytes, 8).
- subscription count = clamp(Q, min_slots_per_service, max_slots_per_service); reject if above binding kNumber_of_sample_slots (20).
- publisher budget = 20 × (slot bytes + binding kSample_prefix_size); receiver contributes zero to this calculation.

The binding fixes the provider pool at 20 samples. The configured queue depth is not the number of allocated provider slots. The aggregate max_total_shm_bytes check covers the computed data publisher budget, not every native allocation or shared control pool. The heartbeat addition accounts for four 16-byte outgoing payload slots (64 bytes per process), not the full native heartbeat SHM overhead. Checked arithmetic rejects overflow. Example: CDR bounds 20 and 37 bytes, queue depths 2 and 5 give 53 message bytes, 56 aligned bytes, subscription count 5, publisher budget 20 × (56 + prefix). Both processes must agree on manifest and ordered configuration.

## Native data framing

| Offset | Field | Bytes |
|---:|---|---:|
| 0 | kind | 2 |
| 2 | provider_id | 2 |
| 4 | service_id | 2 |
| 6 | instance_id | 2 |
| 8 | event_id | 2 |
| 10 | reserved | 2 |
| 12 | generation | 4 |
| 16 | CDR encapsulation and body | variable |

The header is native same-ECU framing, not a DDS network application header or E2E protection. Control messages use separate 32-byte payloads. Native heartbeat uses a separate 16-byte session/sequence payload without MessageHeader. The CDR starts after the header and includes its own encapsulation.

[Header](../../include/network/GatewayTransport.h) · [Sizing implementation](../../src/network/SocomTransport.cpp)
