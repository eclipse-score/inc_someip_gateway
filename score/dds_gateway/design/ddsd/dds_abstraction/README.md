<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# DDS stack abstraction

The runtime depends on `IDdsStack`, not native CycloneDDS handles. The factory creates the registered adapter; DDS participant, publisher, subscriber and topic interfaces expose entity creation. Serialized writer and reader interfaces transport CDR. `ISerializedSampleSink` separates application sample delivery from Admin Topic callbacks. The CycloneDDS registrar must be linked into the executable; main rejects a null factory result.

## Implementation references

- [`include/ddsd/dds/IDdsStack.h`](../../../include/ddsd/dds/IDdsStack.h)
- [`include/ddsd/dds/IDdsParticipant.h`](../../../include/ddsd/dds/IDdsParticipant.h)
- [`include/ddsd/dds/IDdsPublisher.h`](../../../include/ddsd/dds/IDdsPublisher.h)
- [`include/ddsd/dds/IDdsSubscriber.h`](../../../include/ddsd/dds/IDdsSubscriber.h)
- [`include/ddsd/dds/ISerializedSampleSink.h`](../../../include/ddsd/dds/ISerializedSampleSink.h)
- [`src/ddsd/dds/DdsStackFactory.cpp`](../../../src/ddsd/dds/DdsStackFactory.cpp)
- [`src/ddsd/adapter/cyclonedds/CycloneDdsStackRegistrar.cpp`](../../../src/ddsd/adapter/cyclonedds/CycloneDdsStackRegistrar.cpp)

### Class view

```mermaid
classDiagram
    direction TB
    class ParticipantConfig {
    }
    class IDdsStack {
        ~IDdsStack()
        StartDispatch()
        StopDispatchAndDrain()
        create_participant()
    }
    class TopicConfig {
    }
    class IDdsParticipant {
        ~IDdsParticipant()
        create_publisher()
        create_subscriber()
        create_topic()
        get_participant_guid()
    }
    class DataWriterConfig {
    }
    class IDdsDataWriter {
        ~IDdsDataWriter()
        write_cdr()
        write_cdr()
    }
    class IDdsPublisher {
        ~IDdsPublisher()
        create_datawriter()
    }
    class SerializedSampleView {
    }
    class DataReaderConfig {
    }
    class IDdsDataReader {
        ~IDdsDataReader()
        SetSerializedSampleSink()
        set_data_available_callback()
        set_liveliness_changed_callback()
        StopCallbacksAndDrain()
    }
    class IDdsSubscriber {
        ~IDdsSubscriber()
        create_datareader()
    }
    class IDdsTopic {
        ~IDdsTopic()
        get_name()
    }
    class ISerializedSampleSink {
        ~ISerializedSampleSink()
        Acquire()
        Commit()
        Abort()
    }
    class Buffer {
    }
```

[Editable PlantUML source](class_view.puml)

## Interface declaration references

The class view is derived from the supplied header declarations. Method names are shown without full signatures; consult the declarations for parameter types, access qualifiers and overloads. Ownership edges are shown for detected smart-pointer members; borrowed references are explained in the behavioural sections.

- [ddsd/dds/IDdsStack.h](../../../include/ddsd/dds/IDdsStack.h)
- [ddsd/dds/IDdsParticipant.h](../../../include/ddsd/dds/IDdsParticipant.h)
- [ddsd/dds/IDdsPublisher.h](../../../include/ddsd/dds/IDdsPublisher.h)
- [ddsd/dds/IDdsSubscriber.h](../../../include/ddsd/dds/IDdsSubscriber.h)
- [ddsd/dds/IDdsTopic.h](../../../include/ddsd/dds/IDdsTopic.h)
- [ddsd/dds/ISerializedSampleSink.h](../../../include/ddsd/dds/ISerializedSampleSink.h)
