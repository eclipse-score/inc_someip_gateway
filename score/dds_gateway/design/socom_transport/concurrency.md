<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# Concurrency and shutdown

The connection monitor owns publication scheduling and lifecycle reconciliation. A separate heartbeat worker polls and publishes native heartbeat samples without a receive handler, updates freshness and revision under heartbeat_mutex and notifies the monitor on lifecycle changes. It does not execute application availability callbacks. The monitor revalidates freshness and revision before reopening admission. Native callbacks run in the binding context; the code documents that the binding may hold a recursive lock while delivering data. A thread-local DataHandlerScope prohibits Allocate, SendSample and SendAvailability from the same transport's data handler to avoid reversing the data_mutex/binding lock order. Per-resource data_mutex protects publisher state and native server use; ingress_mutex serializes receive lifecycle checks and callbacks. The latter is held across application processing, so callback duration affects ingress latency. Callback and send admission counters protect transport lifetime; outstanding sample leases separately prevent destruction while a caller holds a native allocation.

StopIngressAndDrain must run outside the transport's own callback (enforced precondition). It closes callback admission, stops and joins the heartbeat worker and connection monitor and waits for admitted callbacks. ReleaseResources closes outgoing admission, waits for admitted sends and outstanding sample leases, then destroys native connectors before binding and runtime. These waits are not established bounded-time safety mechanisms. Do not call shutdown from an admitted callback or retain a sample indefinitely.

[Source](../../src/network/SocomTransport.cpp)
