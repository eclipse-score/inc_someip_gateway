<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# Sample transfer and ownership

`Allocate` obtains a transport sample for a resolved service/event. The caller writes CDR into its payload area and `SendSample` frames and submits it. Receive connectors read the IPC header and pass the CDR subspan to the data handler. Sample leases and outstanding sample accounting protect resource lifetime. Stop closes ingress and drains admitted work before release.

## Implementation references

- [`src/network/SocomTransport.cpp`](../../src/network/SocomTransport.cpp)
- [`src/network/TransportSample.cpp`](../../src/network/TransportSample.cpp)
- [`include/network/TransportSender.h`](../../include/network/TransportSender.h)


## Implementation navigation

These symbols are source navigation aids (including calls made by the component), not additional API guarantees.

- [`src/network/TransportSample.cpp`](../../src/network/TransportSample.cpp): `TransportSample::TransportSample`, `TransportSample::IsValid`, `TransportSample::Reset`.
- [`src/network/SocomTransport.cpp`](../../src/network/SocomTransport.cpp): `SocomTransport::SocomTransport`, `SocomTransport::Create`, `SocomTransport::ValidateConfiguration`, `SocomTransport::StartConnectionMonitor`, `SocomTransport::ConnectionMonitorLoop`, `SocomTransport::StopConnectionMonitor`, `SocomTransport::PrepareStorage`, `SocomTransport::PrepareServiceResource`, `SocomTransport::CreateRuntime`, `SocomTransport::CreateSharedMemoryConfiguration`, `SocomTransport::CreateBinding`, `SocomTransport::CreateDataConnectors`, `SocomTransport::RollbackStartup`, `SocomTransport::ResolveService`, `SocomTransport::SetAvailabilityHandler`, `SocomTransport::SetDataHandler`, `SocomTransport::SetLinkDownHandler`, `SocomTransport::SetLinkUpHandler`.


## Allocation and submission are separate transactions

Allocation requires active transport, open outgoing admission, valid publisher resource and event, live peer, enabled server, logical availability, clean state and matching acknowledgement. Gatewayd additionally checks its connected flag. Both data and shared control subscriptions must be ready. Calls from the transport's data callback are refused to avoid native binding re-entry. Successful native allocation registers an outstanding sample lease before leaving send admission.

The caller writes CDR into the writable payload region. Submission moves the sample into a local owner even if the operation is subsequently rejected. It validates owner identity, resource index, event ID, CDR length (at least four bytes and no more than the event bound), and slot capacity. It writes the native header and shrinks the payload to the actual length. Under the service data mutex it rechecks the lifecycle and subscription conditions, including equality of the allocation generation and current generation. Only then does `update_event` transfer the native payload. Every failure path releases the owned sample and its lease. The send guard outlives that release.

On reception the service ingress mutex serializes lifecycle validation with availability changes. The callback rejects short frames, incorrect native event, unknown state, unavailable service, wrong generation, invalid reserved field, mismatched key, unknown application event or oversized CDR. A successful callback receives a borrowed view; it must finish using that view before returning. The transport does not retain an application replay queue.
