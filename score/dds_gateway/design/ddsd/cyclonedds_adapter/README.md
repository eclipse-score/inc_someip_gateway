<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# CycloneDDS adapter

Native entity wrappers create and delete DDS handles. The writer retains a participant anchor and serializes concurrent writes with a per-writer mutex. `write_cdr` obtains the entity sertype, creates serdata with `ddsi_serdata_from_ser_iov`, then calls `dds_writecdr`. The receive path uses `dds_takecdr` and serialized fragments. The writer has a commented-out unref call; this document does not establish native ownership guarantees beyond the visible calls. Application and admin readers share the dispatcher but use distinct delivery interfaces.

## Implementation references

- [`src/ddsd/adapter/cyclonedds/CycloneDdsDataWriter.cpp`](../../../src/ddsd/adapter/cyclonedds/CycloneDdsDataWriter.cpp)
- [`src/ddsd/adapter/cyclonedds/CycloneDdsDataReader.cpp`](../../../src/ddsd/adapter/cyclonedds/CycloneDdsDataReader.cpp)
- [`src/ddsd/adapter/cyclonedds/CycloneDdsDispatcher.cpp`](../../../src/ddsd/adapter/cyclonedds/CycloneDdsDispatcher.cpp)

### Class view

```mermaid
classDiagram
    direction TB
    class ParticipantAnchor {
        ParticipantAnchor()
    }
    class CycloneDdsParticipant {
        CycloneDdsParticipant()
        ~CycloneDdsParticipant()
        Dispatcher()
        CycloneDdsParticipant()
        create_publisher()
        create_subscriber()
        create_topic()
        get_participant_guid()
        participant_anchor_
        domain_id_
        registered_topic_names_
    }
    class CycloneDdsDataReader {
        CycloneDdsDataReader()
        ~CycloneDdsDataReader()
        NativeHandle()
        SetSerializedSampleSink()
        DispatchData()
        DispatchLiveliness()
        set_data_available_callback()
        set_liveliness_changed_callback()
        StopCallbacksAndDrain()
        dispatch_samples()
        anchor_
        reader_handle_
        sample_sink_
        callback_mutex_
        configuration_frozen_
        callback_
        user_ctx_
        admin_buffer_
        liveliness_callback_
        liveliness_user_ctx_
        callback_drain_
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
    class CycloneDdsDataWriter {
        CycloneDdsDataWriter()
        ~CycloneDdsDataWriter()
        write_cdr()
        write_cdr()
        anchor_
        writer_handle_
        write_mutex_
    }
    class CycloneDdsTopic {
        ~CycloneDdsTopic()
        CycloneDdsTopic()
        CycloneDdsTopic()
        build_dynamic_type()
        register_dynamic_type()
        create_topic_descriptor()
        create_topic_entity()
        get_entity_sertype()
        get_name()
        get_handle()
        get_sertype()
        get_data_type()
        anchor_
        owned_topic_name_
        m_topic_name_
        m_data_type_
        m_dynamic_type_
        m_type_info_
        m_topic_descriptor_
        m_topic_handle_
        m_sertype_
        m_owns_dynamic_type_
    }
    class CycloneDdsPublisher {
        CycloneDdsPublisher()
        ~CycloneDdsPublisher()
        CycloneDdsPublisher()
        CycloneDdsPublisher()
        create_datawriter()
        anchor_
        publisher_handle_
    }
    class CycloneDdsSubscriber {
        CycloneDdsSubscriber()
        ~CycloneDdsSubscriber()
        CycloneDdsSubscriber()
        CycloneDdsSubscriber()
        create_datareader()
        anchor_
        subscriber_handle_
    }
    class CycloneDdsStack {
        CycloneDdsStack()
        StartDispatch()
        StopDispatchAndDrain()
        ~CycloneDdsStack()
        CycloneDdsStack()
        CycloneDdsStack()
        create_participant()
        dispatchers_
    }
    CycloneDdsDataReader o-- ParticipantAnchor : anchor_
    CycloneDdsDataWriter o-- ParticipantAnchor : anchor_
    CycloneDdsParticipant o-- ParticipantAnchor : participant_anchor_
    CycloneDdsPublisher o-- ParticipantAnchor : anchor_
    CycloneDdsSubscriber o-- ParticipantAnchor : anchor_
    CycloneDdsTopic o-- ParticipantAnchor : anchor_
    IDdsDataReader <|-- CycloneDdsDataReader
    IDdsDataWriter <|-- CycloneDdsDataWriter
    IDdsParticipant <|-- CycloneDdsParticipant
    IDdsPublisher <|-- CycloneDdsPublisher
    IDdsStack <|-- CycloneDdsStack
    IDdsSubscriber <|-- CycloneDdsSubscriber
    IDdsTopic <|-- CycloneDdsTopic
```

[Editable PlantUML source](class_view.puml)

## Interface declaration references

The class view is derived from the supplied header declarations. Method names are shown without full signatures; consult the declarations for parameter types, access qualifiers and overloads. Ownership edges are shown for detected smart-pointer members; borrowed references are explained in the behavioural sections.

- [ddsd/dds/adapter/cyclonedds/CycloneDdsParticipant.h](../../../include/ddsd/dds/adapter/cyclonedds/CycloneDdsParticipant.h)
- [ddsd/dds/adapter/cyclonedds/CycloneDdsDataReader.h](../../../include/ddsd/dds/adapter/cyclonedds/CycloneDdsDataReader.h)
- [ddsd/dds/adapter/cyclonedds/CycloneDdsDispatcher.h](../../../include/ddsd/dds/adapter/cyclonedds/CycloneDdsDispatcher.h)
- [ddsd/dds/adapter/cyclonedds/CycloneDdsDataWriter.h](../../../include/ddsd/dds/adapter/cyclonedds/CycloneDdsDataWriter.h)
- [ddsd/dds/adapter/cyclonedds/CycloneDdsTopic.h](../../../include/ddsd/dds/adapter/cyclonedds/CycloneDdsTopic.h)
- [ddsd/dds/adapter/cyclonedds/CycloneDdsPublisher.h](../../../include/ddsd/dds/adapter/cyclonedds/CycloneDdsPublisher.h)
- [ddsd/dds/adapter/cyclonedds/CycloneDdsSubscriber.h](../../../include/ddsd/dds/adapter/cyclonedds/CycloneDdsSubscriber.h)
- [ddsd/dds/adapter/cyclonedds/CycloneDdsStack.h](../../../include/ddsd/dds/adapter/cyclonedds/CycloneDdsStack.h)


## Implementation navigation

These symbols are source navigation aids (including calls made by the component), not additional API guarantees.

- [`src/ddsd/adapter/cyclonedds/CycloneDdsDataReader.cpp`](../../../src/ddsd/adapter/cyclonedds/CycloneDdsDataReader.cpp): `CycloneDdsDataReader::CycloneDdsDataReader`, `CycloneDdsDataReader::SetSerializedSampleSink`, `CycloneDdsDataReader::FreezeConfiguration`, `CycloneDdsDataReader::DispatchData`, `CycloneDdsDataReader::DispatchLiveliness`, `CycloneDdsDataReader::StopCallbacksAndDrain`.
- [`src/ddsd/adapter/cyclonedds/CycloneDdsDispatcher.cpp`](../../../src/ddsd/adapter/cyclonedds/CycloneDdsDispatcher.cpp): `CycloneDdsDispatcher::CycloneDdsDispatcher`, `CycloneDdsDispatcher::Register`, `CycloneDdsDispatcher::Unregister`, `CycloneDdsDispatcher::Start`, `CycloneDdsDispatcher::StopAndDrain`, `CycloneDdsDispatcher::Run`.
- [`src/ddsd/adapter/cyclonedds/CycloneDdsParticipant.cpp`](../../../src/ddsd/adapter/cyclonedds/CycloneDdsParticipant.cpp): `CycloneDdsParticipant::CycloneDdsParticipant`.
- [`src/ddsd/adapter/cyclonedds/CycloneDdsPublisher.cpp`](../../../src/ddsd/adapter/cyclonedds/CycloneDdsPublisher.cpp): `CycloneDdsPublisher::CycloneDdsPublisher`.
- [`src/ddsd/adapter/cyclonedds/CycloneDdsStack.cpp`](../../../src/ddsd/adapter/cyclonedds/CycloneDdsStack.cpp): `CycloneDdsStack::StartDispatch`, `CycloneDdsStack::StopDispatchAndDrain`.
- [`src/ddsd/adapter/cyclonedds/CycloneDdsSubscriber.cpp`](../../../src/ddsd/adapter/cyclonedds/CycloneDdsSubscriber.cpp): `CycloneDdsSubscriber::CycloneDdsSubscriber`.
- [`src/ddsd/adapter/cyclonedds/CycloneDdsDataWriter.cpp`](../../../src/ddsd/adapter/cyclonedds/CycloneDdsDataWriter.cpp): `CycloneDdsDataWriter::CycloneDdsDataWriter`.
- [`src/ddsd/adapter/cyclonedds/CycloneDdsTopic.cpp`](../../../src/ddsd/adapter/cyclonedds/CycloneDdsTopic.cpp): `CycloneDdsTopic::CycloneDdsTopic`.


## Native entity and dispatch contract

The adapter is responsible for translating the gateway's DDS interfaces into CycloneDDS handles. A participant anchor is shared by its dependent wrappers. A reader unregisters from the dispatcher before deleting its native reader handle. Writer destruction calls `dds_delete`; a negative return is logged. The writer mutex covers sertype lookup, serdata construction and `dds_writecdr`, so concurrent writes to the same writer cannot interleave these operations. It does not serialize all writers globally.

### Application reader versus Admin reader

The application reader receives an `ISerializedSampleSink` during initialization. The Admin reader instead receives a callback and context pointer. The two mechanisms are mutually exclusive; callback configuration is frozen before dispatch. Liveliness callback registration is independent of the data callback. Application readers therefore do not need an intermediate application-sized buffer inside the adapter. Admin readers use a dedicated bounded buffer.

### Taking and releasing a serialized sample

`DispatchData` executes a batch of at most 32 calls to `dispatch_samples`. Each call takes one sample with `dds_takecdr(..., DDS_ANY_STATE)`. Zero samples ends the batch; a negative return is an error. Invalid-data notifications are discarded after releasing the serdata reference. For a valid application sample, the sink must acquire a destination of sufficient capacity. Failure releases the DDS sample and consumes that sample without forwarding it. For Admin data, a sample exceeding the Admin buffer is rejected.

The copy loop asks `ddsi_serdata_to_ser_ref` for the remaining serialized bytes, verifies non-null reference and pointer, positive length, remaining source length and destination capacity, copies the fragment and releases the fragment reference. After the loop it releases the original serdata. A malformed fragment aborts the sink; successful copying commits the actual length. Admin callbacks receive a borrowed view valid during the callback. A failed commit ends the dispatch batch with an error. The batch limit is a fairness measure, not a configured history depth or delivery guarantee.

### Publication boundary

The writer passes an iovec pointing at the complete CDR sample (including encapsulation) to `ddsi_serdata_from_ser_iov` and submits the result with `dds_writecdr`. The adapter does not prepend the local IPC header to DDS data. The internal DDS serdata ownership and copying contract depends on the linked CycloneDDS implementation; the gateway does not claim zero-copy network transmission.
