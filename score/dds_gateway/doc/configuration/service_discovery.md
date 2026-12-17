<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# Explicit service discovery receive configuration

This complete gateway JSON illustrates the mapping. Match instance specifiers, event names and native type layout in the mw::com manifest. It is a source-derived example, not an executed scenario. Receive-side Gatewayd application delivery is implemented through RemoteServiceManager and RemoteServiceInstance.

```json
{
  "provider_id": 20002,
  "dataTypes": [
    {
      "id": "DoorStatus",
      "dds_type_name": "com::example::DoorStatus",
      "default_representation": "XCDR1",
      "typeDefinition": [
        {
          "name": "door_id",
          "kind": "uint8"
        },
        {
          "name": "is_open",
          "kind": "bool"
        }
      ]
    }
  ],
  "ddsToMwcomRoutes": [
    {
      "instance_specifier": "app/Service100_1",
      "service_id": 100,
      "instance_id": 1,
      "events": [
        {
          "event_id": 1,
          "event_name": "Event1",
          "data_type_id": "DoorStatus",
          "queue_depth": 2,
          "dds_endpoint": {
            "domain_ids": [
              0
            ],
            "topic_name": "vehicle/s100_i1_e1"
          }
        }
      ]
    }
  ],
  "explicitServiceDiscovery": {
    "enabled": true,
    "admin_topics": [
      {
        "domain_id": 0,
        "admin_topic": "admin/domain0/service_discovery"
      }
    ]
  }
}
```

## Implementation references

- [`src/configparser/ConfigParser.cpp`](../../src/configparser/ConfigParser.cpp)
- [`src/types/TypeCompiler.cpp`](../../src/types/TypeCompiler.cpp)
