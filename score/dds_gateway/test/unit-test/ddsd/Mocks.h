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

#include "score/dds_gateway/include/configparser/Config.h"
#include "score/dds_gateway/include/runtime/RuntimeCapacity.h"
#include "score/dds_gateway/include/types/TypeRegistry.h"
#include "score/dds_gateway/include/ddsd/dds/IDdsParticipant.h"
#include "score/dds_gateway/include/ddsd/dds/IDdsPublisher.h"
#include "score/dds_gateway/include/ddsd/dds/IDdsStack.h"
#include "score/dds_gateway/include/ddsd/dds/IDdsSubscriber.h"
#include "score/dds_gateway/include/ddsd/dds/IDdsTopic.h"
#include "score/dds_gateway/include/network/GatewayTransport.h"
#include "score/dds_gateway/include/network/IAvailabilitySender.h"
#include "score/dds_gateway/include/network/ISocomControl.h"
#include "score/dds_gateway/include/network/TransportSender.h"
#include "score/dds_gateway/include/network/TransportReceiver.h"

namespace dds_gateway::ddsd::test {

// =========================================================================
// network:: interface mocks
// =========================================================================

class MockTransportSender : public network::TransportSender {
public:
    MOCK_METHOD(score::Result<network::TransportSample>, Allocate,
                (network::ServiceIndex service_index, service::EventId event), (noexcept, override));
    MOCK_METHOD(score::Result<void>, SendSample,
                (network::ServiceIndex service_index, service::EventId event, network::TransportSample&& sample, std::size_t cdr_bytes), (noexcept, override));
    MOCK_METHOD(score::Result<std::size_t>, MaxPayloadBytes,
                (network::ServiceIndex service_index), (const, noexcept, override));
    MOCK_METHOD(bool, IsReady, (), (const, noexcept, override));
};

class MockAvailabilitySender : public network::IAvailabilitySender {
public:
    MOCK_METHOD(score::Result<void>, SendAvailability,
                (network::ServiceIndex service_index, bool available), (override));
};

class MockSocomControl : public network::ISocomControl {
public:
    MOCK_METHOD(score::Result<void>, PrepareStorage,
                (const config::ParsedConfig& config, const dds::TypeRegistry& types, const runtime::RuntimeCapacity& capacity), (override));
    MOCK_METHOD(score::Result<network::ServiceIndex>, ResolveService,
                (service::ProviderId provider, service::ServiceId service_id, service::InstanceId instance, network::TransportDirection direction), (const, noexcept, override));
    MOCK_METHOD(void, SetLinkDownHandler, (network::ISocomControl::LinkHandler handler), (override));
    MOCK_METHOD(void, SetLinkUpHandler, (network::ISocomControl::LinkHandler handler), (override));
    MOCK_METHOD(score::Result<void>, Start, (), (noexcept, override));
    MOCK_METHOD(void, StopIngressAndDrain, (), (noexcept, override));
    MOCK_METHOD(void, ReleaseResources, (), (noexcept, override));
    MOCK_METHOD(void, StopAndDrain, (), (noexcept, override));
};

class MockTransportReceiver : public network::TransportReceiver {
public:
    MOCK_METHOD(void, SetDataHandler, (network::TransportReceiver::DataHandler handler), (noexcept, override));
    MOCK_METHOD(void, SetAvailabilityHandler, (network::TransportReceiver::AvailabilityHandler handler), (noexcept, override));
};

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
    MOCK_METHOD(score::Result<void>, StartDispatch, (), (override));
    MOCK_METHOD(score::Result<void>, StopDispatchAndDrain, (), (override));
};

} // namespace dds_gateway::ddsd::test

#endif  // DDS_GATEWAY_TEST_UNIT_TEST_DDSD_MOCKS_H
