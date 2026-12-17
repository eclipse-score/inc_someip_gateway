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
#ifndef DDSGATEWAY_COMMUNICATION_DDS_IDDSTOPIC_H
#define DDSGATEWAY_COMMUNICATION_DDS_IDDSTOPIC_H

#include <string>

namespace dds
{

class IDdsTopic {
public:
    virtual ~IDdsTopic() = default;

    virtual const std::string_view& get_name() const = 0;

};

} // namespace dds

#endif
// DDSGATEWAY_COMMUNICATION_DDS_IDDSTOPIC_H
