<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# Communication architecture

Outbound: native mw::com sample → GenericProxy → dynamic CDR serialization into SOCom sample → DDSD → configured DDS writers. Inbound: DDS reader → serialized sample sink → SOCom → RemoteServiceManager → GenericSkeleton allocation → direct deserialization → native Send. The shared control plane gates both directions using logical availability and generation. Gatewayd is the ASIL-B target and DDSD QM; this is architectural allocation, not qualification.

[Gatewayd design](../../../design/gatewayd/README.md) · [DDSD design](../../../design/ddsd/README.md) · [Transport](../../../design/socom_transport/README.md)
