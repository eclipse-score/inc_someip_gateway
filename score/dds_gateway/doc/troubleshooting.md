<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# Troubleshooting

No data: check instance specifier, event name, datatype, domain/topic, connector availability and IPC channel. No discovery: check explicit discovery enablement, admin topic per domain and expected provider. Unexpected stop offer: inspect domain liveliness changes. No inbound application data: inspect logical availability, token/generation synchronization, native subscriptions, GenericSkeleton offer and deserialization results.

## Implementation references

- [`src/configparser/ConfigParser.cpp`](../src/configparser/ConfigParser.cpp)
- [`src/network/SocomTransport.cpp`](../src/network/SocomTransport.cpp)
- [`src/ddsd/admin/AdminTopicSubscriber.cpp`](../src/ddsd/admin/AdminTopicSubscriber.cpp)
- [`src/gatewayd/RemoteServiceManager.cpp`](../src/gatewayd/RemoteServiceManager.cpp)
