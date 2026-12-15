<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# DDS topology

`BuildDomains` creates a participant and associated publisher/subscriber context for each unique configured domain. `BuildTopics` resolves the registered datatype and reuses topics by domain and topic name. Receive routes must have exactly one source domain; transmit routes can fan out to several domains. A topic/domain pair cannot be configured with conflicting datatype IDs.

## Implementation references

- [`src/ddsd/DdsdTopology.cpp`](../../../src/ddsd/DdsdTopology.cpp)
- [`include/ddsd/DdsdTopology.h`](../../../include/ddsd/DdsdTopology.h)
- [`src/configparser/ConfigParser.cpp`](../../../src/configparser/ConfigParser.cpp)

### Class view

```mermaid
classDiagram
    direction TB
    class DomainContext
    class DdsdRuntime
    class IDdsStack
    class IDdsParticipant
    class IDdsPublisher
    class IDdsSubscriber
    class IDdsTopic
    DdsdRuntime *-- DomainContext
    DomainContext --> IDdsParticipant
    DomainContext --> IDdsPublisher
    DomainContext --> IDdsSubscriber
    IDdsStack ..> IDdsParticipant : creates
    IDdsParticipant ..> IDdsTopic : creates
```

[Editable PlantUML source](class_view.puml)

## Interface declaration references

The class view is derived from the supplied header declarations. Method names are shown without full signatures; consult the declarations for parameter types, access qualifiers and overloads. Ownership edges are shown for detected smart-pointer members; borrowed references are explained in the behavioural sections.

- [ddsd/DdsdTopology.h](../../../include/ddsd/DdsdTopology.h)


## Deployment example and entity cardinality

Consider service 100/1 with events 10 and 11. Event 10 is published on domains 1 and 2 under topic `Speed`; event 11 is published only on domain 1 under `Status`. The topology contains two participants, two publishers, two subscribers and three application topics. The publication service creates three writers. An incoming event on domain 1 adds a reader; if its topic and type already exist in that domain, it reuses the topic object rather than creating a second topic. Admin entities are additional and are constructed only when explicit discovery is enabled.

The participant is a domain-level resource; a topic is a domain/name-level resource; a writer or reader belongs to a configured event endpoint. These scopes are deliberately distinct. A topic can be reused without sharing the writer's history or reader's sample sink. The `TopicKey` function constructs the lookup string from the decimal domain ID and topic name separated by `/`. `EnsureTopic` returns immediately for an existing key; type consistency is therefore checked by configuration validation before this stage.

Creation is ordered: participant, publisher, subscriber, application topics, Admin Topic contexts, then endpoint services. Missing participant/publisher/subscriber or topic creation errors abort topology construction. Application writer creation can instead yield partial fan-out, as described in the publication design. Domain and topic maps must outlive the services that use them. Native adapter wrappers retain participant anchors to keep the underlying participant alive while dependent entities exist.
