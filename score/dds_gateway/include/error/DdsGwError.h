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
#ifndef DDSGATEWAY_DDSGWERROR_H
#define DDSGATEWAY_DDSGWERROR_H

#include "score/result/result.h"
#include <string_view>

namespace dds
{

/// @brief Defines the specific error codes for the DDS Gateway.
enum class DdsGwError : score::result::ErrorCode
{
    Ok = 0,
    Error,
    BadParameter,
    PreconditionNotMet,
    OutOfResources,
    Unsupported,

    // --- Participant errors ---
    ParticipantCreationFailed,
    ParticipantLookupFailed,

    // --- Topic errors ---
    TopicCreationFailed,
    TopicAlreadyExists,
    TopicTypeMismatch,

    // --- Dynamic type errors ---
    DynamicTypeBuildFailed,
    DynamicTypeRegistrationFailed,
    DynamicTypeNotFound,

    // --- Publisher / Subscriber errors ---
    PublisherCreationFailed,
    SubscriberCreationFailed,
    EventNotFound,
    ProxyCreationFailed,

    // --- Service Discovery  errors ---
    DuplicateServiceConfiguration,
    InvalidInstanceSpecifier,
    DiscoveryStartFailed,
    ServiceInstanceCreationFailed,

    // --- Detailed Service  errors ---
    DuplicateEventId,
    ProxyAlreadyBound,
    EventNotInitialized,
    ConfigurationMismatch,
    NullPointerArgument,
    DuplicateTypeRegistration,

    // --- Writer / Reader errors ---
    WriterCreationFailed,
    ReaderCreationFailed,

    // --- Lifecycle errors ---
    AlreadyInitialized,
    NotInitialized,
    ShutdownFailed,

    // --- Configuration errors ---
    ConfigurationParseFailed,
    InvalidConfigurationFormat,
    MissingRequiredField,
    InvalidConfigurationValue,
    DuplicateConfigurationEntry,
};

/// @brief The error domain for DDS Gateway specific errors.
class DdsGwErrorDomain final : public score::result::ErrorDomain
{
  public:
    std::string_view MessageFor(score::result::ErrorCode const& code) const noexcept override
    {
        switch (code)
        {
            case static_cast<score::result::ErrorCode>(DdsGwError::Ok): return "Success";
            case static_cast<score::result::ErrorCode>(DdsGwError::Error): return "An unspecified error occurred";
            case static_cast<score::result::ErrorCode>(DdsGwError::BadParameter): return "A parameter was invalid";
            case static_cast<score::result::ErrorCode>(DdsGwError::PreconditionNotMet): return "A precondition was not met";
            case static_cast<score::result::ErrorCode>(DdsGwError::OutOfResources): return "Out of resources";
            case static_cast<score::result::ErrorCode>(DdsGwError::Unsupported): return "The requested operation is unsupported";

            // Configuration
            case static_cast<score::result::ErrorCode>(DdsGwError::ConfigurationParseFailed):
                return "Failed to parse configuration";
            case static_cast<score::result::ErrorCode>(DdsGwError::InvalidConfigurationFormat):
                return "Invalid configuration format";
            case static_cast<score::result::ErrorCode>(DdsGwError::MissingRequiredField):
                return "Missing required configuration field";
            case static_cast<score::result::ErrorCode>(DdsGwError::InvalidConfigurationValue):
                return "Invalid configuration value";
            case static_cast<score::result::ErrorCode>(DdsGwError::DuplicateConfigurationEntry):
                return "Duplicate configuration entry";

            // Participant
            case static_cast<score::result::ErrorCode>(DdsGwError::ParticipantCreationFailed): return "Failed to create DDS participant";
            case static_cast<score::result::ErrorCode>(DdsGwError::ParticipantLookupFailed): return "Failed to look up DDS participant";

            // Topic
            case static_cast<score::result::ErrorCode>(DdsGwError::TopicCreationFailed): return "Failed to create DDS topic";
            case static_cast<score::result::ErrorCode>(DdsGwError::TopicAlreadyExists): return "DDS topic already exists with conflicting configuration";
            case static_cast<score::result::ErrorCode>(DdsGwError::TopicTypeMismatch): return "DDS topic type does not match the expected type";

            // Dynamic type
            case static_cast<score::result::ErrorCode>(DdsGwError::DynamicTypeBuildFailed): return "Failed to build dynamic type";
            case static_cast<score::result::ErrorCode>(DdsGwError::DynamicTypeRegistrationFailed): return "Failed to register dynamic type";
            case static_cast<score::result::ErrorCode>(DdsGwError::DynamicTypeNotFound): return "Dynamic type not found";

            // Publisher / Subscriber
            case static_cast<score::result::ErrorCode>(DdsGwError::PublisherCreationFailed): return "Failed to create DDS publisher";
            case static_cast<score::result::ErrorCode>(DdsGwError::SubscriberCreationFailed): return "Failed to create DDS subscriber";
            case static_cast<score::result::ErrorCode>(DdsGwError::EventNotFound): return "Configured event not found in service";
            case static_cast<score::result::ErrorCode>(DdsGwError::ProxyCreationFailed): return "Failed to create proxy for service";

            // Service Discovery
            case static_cast<score::result::ErrorCode>(DdsGwError::DuplicateServiceConfiguration): return "Duplicate service configuration detected";
            case static_cast<score::result::ErrorCode>(DdsGwError::InvalidInstanceSpecifier): return "Invalid instance specifier";
            case static_cast<score::result::ErrorCode>(DdsGwError::DiscoveryStartFailed): return "Failed to start service discovery";
            case static_cast<score::result::ErrorCode>(DdsGwError::ServiceInstanceCreationFailed): return "Failed to create service instance";

            // Detailed Service
            case static_cast<score::result::ErrorCode>(DdsGwError::DuplicateEventId): return "Duplicate event ID configured in service";
            case static_cast<score::result::ErrorCode>(DdsGwError::ProxyAlreadyBound): return "GenericProxy is already bound to service instance";
            case static_cast<score::result::ErrorCode>(DdsGwError::EventNotInitialized): return "Event context has not been initialized";
            case static_cast<score::result::ErrorCode>(DdsGwError::ConfigurationMismatch): return "Service configuration mismatch";
            case static_cast<score::result::ErrorCode>(DdsGwError::NullPointerArgument): return "Null pointer provided for required argument";
            case static_cast<score::result::ErrorCode>(DdsGwError::DuplicateTypeRegistration): return "Dynamic type already registered in registry";

            // Writer / Reader
            case static_cast<score::result::ErrorCode>(DdsGwError::WriterCreationFailed): return "Failed to create DDS data writer";
            case static_cast<score::result::ErrorCode>(DdsGwError::ReaderCreationFailed): return "Failed to create DDS data reader";

            // Lifecycle
            case static_cast<score::result::ErrorCode>(DdsGwError::AlreadyInitialized): return "Component is already initialized";
            case static_cast<score::result::ErrorCode>(DdsGwError::NotInitialized): return "Component has not been initialized";
            case static_cast<score::result::ErrorCode>(DdsGwError::ShutdownFailed): return "Shutdown procedure failed";
            default: return "Unknown DDS Gateway future Error";
        }
    }
};

// inline: one object for the whole program. score::result::Error compares domains by address,
// so a copy per .cpp file would make two equal errors compare unequal.
inline constexpr DdsGwErrorDomain dds_gw_error_domain;

/// @brief Creates a score::result::Error from our custom DdsGwError enum.
inline score::result::Error MakeError(DdsGwError code, std::string_view user_message = "") noexcept
{
    return {static_cast<score::result::ErrorCode>(code), dds_gw_error_domain, user_message};
}

/// @brief Creates a score::result::Error by mapping from the legacy DdsStatus.
/// This allows lower-level modules to return DdsStatus while being compatible
/// with the new error system.
/*inline score::result::Error MakeError(DdsStatus code, std::string_view user_message = "") noexcept
{
    return MakeError(static_cast<DdsGwError>(code), user_message);
}*/

} // namespace dds

#endif // DDSGATEWAY_DDSGWERROR_H
