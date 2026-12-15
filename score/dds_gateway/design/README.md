<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# DDS Gateway software design description

Read configuration first, then DDSD and shared components. Gatewayd notes preserve the current implementation boundary.

## Documentation

- [Configuration design](configuration/README.md)
- [Configuration validation](configuration/configuration_validation.md)
- [Datatype configuration](configuration/data_types.md)
- [DDS endpoint configuration](configuration/dds_configuration.md)
- [Runtime capacity](configuration/runtime_capacity.md)
- [Service and event mapping](configuration/service_mapping.md)
- [IPC configuration](configuration/transport_configuration.md)
- [DDSD software design description](ddsd/README.md)
- [Concurrency and synchronization](ddsd/concurrency/README.md)
- [CycloneDDS adapter](ddsd/cyclonedds_adapter/README.md)
- [Data publishing: SOCom to DDS](ddsd/data_publishing/README.md)
- [Data subscription: DDS to SOCom](ddsd/data_subscription/README.md)
- [DDS stack abstraction](ddsd/dds_abstraction/README.md)
- [Error handling](ddsd/error_handling/README.md)
- [Partial restart](ddsd/partial_restart/README.md)
- [Resource and memory management](ddsd/resource_management/README.md)
- [DDSD runtime and lifecycle](ddsd/runtime/README.md)
- [Explicit service discovery](ddsd/service_discovery/README.md)
- [Admin Topic wire format and QoS](ddsd/service_discovery/admin_topic.md)
- [Availability registry](ddsd/service_discovery/availability_registry.md)
- [DDS topology](ddsd/topology/README.md)
- [Gatewayd current implementation](gatewayd/README.md)
- [Dynamic serialization](serialization/README.md)
- [Serialized size calculation](serialization/serialized_size_calculation.md)
- [XCDR1 representation](serialization/xcdr1.md)
- [SOCom transport design](socom_transport/README.md)
- [Connection management](socom_transport/connection_management.md)
- [Sample transfer and ownership](socom_transport/sample_transfer.md)
- [Service availability](socom_transport/service_availability.md)
- [Shared memory layout](socom_transport/shared_mem_layout.md)
- [Dynamic type system](type_system/README.md)
- [Native memory layout](type_system/native_memory_layout.md)
- [Type compiler](type_system/type_compiler.md)
- [Type registry](type_system/type_registry.md)

## Basic architectural thoughts

### Separate application and network concerns
Gatewayd owns the native application representation; DDSD owns DDS entities. A native sample may contain alignment padding that cannot be treated as CDR. The serialized boundary allows DDSD to route bytes without interpreting native offsets. This is not a claim of zero-copy end-to-end transmission.

### Separate availability and data
A configured route is a potential communication path, not proof that its provider is offering. Availability is registered with SOCom separately from sample transfer. Admin Topic announcements carry application-level availability across the network. DDS endpoint creation alone is insufficient to declare a service available.

### Configure topology before dispatch
The runtime builds types, domains and topics before creating routing services. Transport storage is prepared before callbacks are enabled. This ordering matters because callbacks may execute as soon as the transport starts. DDS dispatch begins after transport startup, so receive sinks have an initialized transport dependency.

### Ownership and shutdown
Routing contexts and transport buffers must outlive callbacks that reference them. StopAndDrain is a lifetime boundary, not simply a request to stop a thread. The DDSD destructor terminates if safe draining cannot be established. See the runtime and concurrency designs for the actual ordering.

### Scope of the architecture
The architecture describes two Gateway processes per ECU. Both application-facing directions are implemented. Linux and QNX are target platforms; the source snapshot does not establish QNX validation.



## Architectural contracts and reading order

A contributor should first distinguish four identities: application service instance, application event, DDS topic/domain, and local transport resource. The first is stable across offer cycles; the event selects a datatype; a topic/domain identifies a network endpoint; the transport index is a process-local lookup optimization. Do not use the index as a network identifier. A service can have several events and a transmit event can fan out to several domains. Availability is service-level, not event-level.

The design is divided into preparation, activation, steady-state operation and quiescence. Preparation builds the tables and objects that callbacks will reference. Activation exposes connectors and starts dispatch. Steady state updates mutable availability and transfers samples without rebuilding the topology. Quiescence closes admission before destroying dependencies. These phases are necessary because native callbacks can run synchronously during registration and activation; a process being constructed is not necessarily isolated from its peers.

The [end-to-end use cases](use_cases/README.md) connect the component documents. Read them before studying individual classes. The [transport protocol walkthrough](socom_transport/protocol_walkthrough.md) explains the independent state machines that determine readiness. The [configuration walkthrough](configuration/deployment_walkthrough.md) explains how one application service becomes runtime objects. The [serialization walkthrough](serialization/wire_walkthrough.md) illustrates the native and wire representations.

### Safety and performance boundaries

The process split is a design choice supporting an ASIL-B target for Gatewayd and QM for DDSD; it does not establish freedom from interference or safety qualification. Shared memory avoids a separate IPC payload staging buffer in the gateway path, but native serialization and DDS fragment copying still occur. A fixed-size transport resource table does not prove that the native middleware avoids heap allocation. These distinctions matter when interpreting timing, resource and safety requirements.


[Source navigation index](source_navigation.md)
