<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# Concurrency and synchronization

A participant dispatcher owns a WaitSet, stop guard condition and worker thread. Reader registration attaches a read condition with tag `2*i+1` and a liveliness status attachment with tag `2*i+2`; tag zero is the stop guard. The worker waits using `dds_waitset_wait` and dispatches triggered readers. Shutdown wakes and joins the worker. Writer mutexes serialize individual writer transactions. SOCom has its own callback and send admission mechanisms and connection monitor, plus a dedicated native heartbeat polling worker without receive-handler registration. These are distinct execution contexts; no global lock-free or non-blocking guarantee is asserted.

## Implementation references

- [`src/ddsd/adapter/cyclonedds/CycloneDdsDispatcher.cpp`](../../../src/ddsd/adapter/cyclonedds/CycloneDdsDispatcher.cpp)
- [`src/ddsd/adapter/cyclonedds/CycloneDdsDataWriter.cpp`](../../../src/ddsd/adapter/cyclonedds/CycloneDdsDataWriter.cpp)
- [`src/network/SocomTransport.cpp`](../../../src/network/SocomTransport.cpp)
- [`include/ddsd/CallbackDrain.h`](../../../include/ddsd/CallbackDrain.h)

### Class view

```mermaid
classDiagram
    direction TB
    class CallbackDrain {
        CallbackDrain()
        CallbackDrain()
        in_flight_
        mutex_
        cv_
    }
    class CallbackAdmission {
        admitted_
    }
    class CycloneDdsDispatcher {
        CycloneDdsDispatcher()
        ~CycloneDdsDispatcher()
        Register()
        Unregister()
        Start()
        StopAndDrain()
        Run()
        waitset_
        stop_guard_
        readers_
        mutex_
        worker_
        stopping_
        lifecycle_cv_
        joining_
        started_
        triggered_
    }
    class Entry {
    }
```

[Editable PlantUML source](class_view.puml)

## Interface declaration references

The class view is derived from the supplied header declarations. Method names are shown without full signatures; consult the declarations for parameter types, access qualifiers and overloads. Ownership edges are shown for detected smart-pointer members; borrowed references are explained in the behavioural sections.

- [ddsd/CallbackDrain.h](../../../include/ddsd/CallbackDrain.h)
- [ddsd/dds/adapter/cyclonedds/CycloneDdsDispatcher.h](../../../include/ddsd/dds/adapter/cyclonedds/CycloneDdsDispatcher.h)


## Implementation navigation

These symbols are source navigation aids (including calls made by the component), not additional API guarantees.

- [`src/ddsd/adapter/cyclonedds/CycloneDdsDispatcher.cpp`](../../../src/ddsd/adapter/cyclonedds/CycloneDdsDispatcher.cpp): `CycloneDdsDispatcher::CycloneDdsDispatcher`, `CycloneDdsDispatcher::Register`, `CycloneDdsDispatcher::Unregister`, `CycloneDdsDispatcher::Start`, `CycloneDdsDispatcher::StopAndDrain`, `CycloneDdsDispatcher::Run`.
