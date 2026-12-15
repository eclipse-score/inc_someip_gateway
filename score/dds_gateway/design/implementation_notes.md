<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# Integration constraints

The process split defines architectural responsibilities, not a safety certification. Linux and QNX are target platforms; platform-specific build and runtime qualification is outside this design description.

The Admin Topic liveliness handler invalidates known keys on the affected domain, not an individually identified writer. Deployments requiring independent failure isolation must account for this behaviour. Admin epochs use wall-clock seconds plus a per-key sequence; clocks and restart timing affect freshness comparisons.

SOCom acknowledgement confirms acceptance of a logical state, not the success of the application-facing offer. The control timing and internal IPC identifiers are fixed in the implementation. Remote withdrawal waits for admitted deliveries to finish without a configured timeout. The native middleware may allocate memory during operations; no allocation-free or bounded execution-time guarantee is implied by preallocation of gateway-owned tables.

The IPC routing header is local framing; it is not an end-to-end protection mechanism. Application payload E2E protection is not provided by this implementation.
