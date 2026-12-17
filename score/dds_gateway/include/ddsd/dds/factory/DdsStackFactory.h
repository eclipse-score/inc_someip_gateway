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
#ifndef DDSGATEWAY_COMMUNICATION_FACTORY_DDSSTACKFACTORY_H
#define DDSGATEWAY_COMMUNICATION_FACTORY_DDSSTACKFACTORY_H

#include <functional>
#include <memory>
#include "score/dds_gateway/include/ddsd/dds/IDdsStack.h"

namespace dds
{
/// @brief Creates an instance of the linked DDS stack implementation.
std::unique_ptr<IDdsStack> create_dds_stack();

/// @brief Registers a function that can create a DDS stack. Should only be called once.
void register_dds_stack_creator(std::function<std::unique_ptr<IDdsStack>()> creator);
}
#endif // DDSGATEWAY_COMMUNICATION_FACTORY_DDSSTACKFACTORY_H
