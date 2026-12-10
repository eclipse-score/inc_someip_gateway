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
#ifndef DDS_GATEWAY_DDSD_ADMIN_ADMINTOPICCODEC_H
#define DDS_GATEWAY_DDSD_ADMIN_ADMINTOPICCODEC_H

#include <cstddef>
#include <cstdint>
#include <vector>

#include "score/dds_gateway/include/ddsd/admin/AdminTopicTypes.h"
#include "score/result/result.h"

namespace dds_gateway::ddsd::admin {

/// @brief Serializes `sample` into a CDR byte buffer (encapsulation header
/// + fields in AdminTopicSchema.h order), ready for IDdsDataWriter::write_cdr().
/// @param sample The logical AdminTopicSample to serialize.
/// @return A byte vector containing the CDR payload.
score::Result<std::vector<std::uint8_t>> EncodeAdminTopicSample(const AdminTopicSample& sample);

/// @brief Deserializes a CDR byte buffer (as received via
/// dds::SerializedSampleView) into an AdminTopicSample. `data` only needs
/// to remain valid for the duration of this call -- nothing is retained.
/// @param data Pointer to the raw CDR bytes.
/// @param size The size of the CDR payload in bytes.
/// @return The decoded AdminTopicSample on success, or an error.
score::Result<AdminTopicSample> DecodeAdminTopicSample(const void* data, std::size_t size);

}  // namespace dds_gateway::ddsd::admin

#endif  // DDS_GATEWAY_DDSD_ADMIN_ADMINTOPICCODEC_H
