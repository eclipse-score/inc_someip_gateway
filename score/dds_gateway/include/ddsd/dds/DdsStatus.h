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
#ifndef DDSGATEWAY_COMMUNICATION_DDS_DDSSTATUS_H
#define DDSGATEWAY_COMMUNICATION_DDS_DDSSTATUS_H

namespace dds
{

/// @brief Represents the status of a DDS operation.
enum class DdsStatus
{
    Ok,
    Error,
    Unsupported,
    BadParameter,
    PreconditionNotMet,
    OutOfResources,
    NotEnabled,
    ImmutablePolicy,
    InconsistentPolicy,
    AlreadyDeleted,
    Timeout,
    NoData,
    IllegalOperation,
};

} // namespace dds

#endif // DDSGATEWAY_COMMUNICATION_DDS_DDSSTATUS_H
