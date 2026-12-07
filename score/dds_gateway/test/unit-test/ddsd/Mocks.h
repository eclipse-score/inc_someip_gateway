/********************************************************************************
 * Copyright (c) 2026 Contributors to the Eclipse Foundation
 *
 * See the NOTICE file(s) distributed with this work for additional
 * information regarding copyright ownership.
 *
 * This program and the accompanying materials are made available under the
 * terms of the Apache License Version 2.0 which is available at
 * https://www.apache.org/licenses/LICENSE-2.0
 *
 * SPDX-License-Identifier: Apache-2.0
 ********************************************************************************/
#ifndef DDS_GATEWAY_TEST_UNIT_TEST_DDSD_MOCKS_H
#define DDS_GATEWAY_TEST_UNIT_TEST_DDSD_MOCKS_H
#include <gmock/gmock.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "score/dds_gateway/include/ddsd/dds/IDdsParticipant.h"
#include "score/dds_gateway/include/ddsd/dds/IDdsPublisher.h"
#include "score/dds_gateway/include/ddsd/dds/IDdsStack.h"
#include "score/dds_gateway/include/ddsd/dds/IDdsSubscriber.h"
#include "score/dds_gateway/include/ddsd/dds/IDdsTopic.h"
#include "score/dds_gateway/include/network/GatewayTransport.h"

namespace dds_gateway::ddsd::test {

// =========================================================================
// dds:: interface mocks
// =========================================================================

class MockDdsDataWriter : public dds::IDdsDataWriter {
public:
    // IDdsDataWriter declares TWO overloads of write_cdr -- both pure
    // virtual. Both must be mocked or the class stays abstract.
    MOCK_METHOD(dds::DdsStatus, write_cdr,
                (const void* payload, std::size_t size, dds::DataRepresentation repr),
                (override));
    MOCK_METHOD(dds::DdsStatus, write_cdr,
                (const void* payload, std::size_t size),
                (override));
};

class MockDdsDataReader : public dds::IDdsDataReader {
public:
    MOCK_METHOD(score::Result<void>, set_data_available_callback,
                (::dds::DataAvailableCallback cb, void* user_ctx), (override));
    MOCK_METHOD(score::Result<void>, set_liveliness_changed_callback,
                (::dds::LivelinessChangedCallback cb, void* user_ctx), (override));
    MOCK_METHOD(score::Result<void>, SetSerializedSampleSink,
                (::dds::ISerializedSampleSink* sink), (override));
    MOCK_METHOD(score::Result<void>, StopCallbacksAndDrain, (), (override));
};

class MockDdsTopic : public dds::IDdsTopic {
public:
    MockDdsTopic() = default;
    explicit MockDdsTopic(std::string_view name) : name_(name) {}

    MOCK_METHOD(const std::string_view&, get_name, (), (const, override));

    std::string_view name_{"TestTopic"};
};

class MockDdsPublisher : public dds::IDdsPublisher {
public:
    MOCK_METHOD(score::Result<std::unique_ptr<dds::IDdsDataWriter>>, create_datawriter,
                (std::shared_ptr<dds::IDdsTopic> topic, const dds::DataWriterConfig& config),
                (override));
};

class MockDdsSubscriber : public dds::IDdsSubscriber {
public:
    MOCK_METHOD(score::Result<std::unique_ptr<dds::IDdsDataReader>>, create_datareader,
                (std::shared_ptr<dds::IDdsTopic> topic, const dds::DataReaderConfig& config),
                (override));
};

class MockDdsParticipant : public dds::IDdsParticipant {
public:
    MOCK_METHOD(score::Result<std::unique_ptr<dds::IDdsPublisher>>, create_publisher, (), (override));
    MOCK_METHOD(score::Result<std::unique_ptr<dds::IDdsSubscriber>>, create_subscriber, (), (override));
    MOCK_METHOD(score::Result<std::shared_ptr<dds::IDdsTopic>>, create_topic,
                (const dds::TopicConfig& config), (override));
    MOCK_METHOD(score::Result<std::string>, get_participant_guid, (), (const, override));
};

class MockDdsStack : public dds::IDdsStack {
public:
    MOCK_METHOD(score::Result<std::unique_ptr<dds::IDdsParticipant>>, create_participant,
                (const dds::ParticipantConfig& config), (override));
};

} // namespace dds_gateway::ddsd::test

#endif  // DDS_GATEWAY_TEST_UNIT_TEST_DDSD_MOCKS_H
