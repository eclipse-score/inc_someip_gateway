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

#include "score/dds_gateway/include/ddsd/dds/factory/DdsStackFactory.h"

#include <functional>
#include <stdexcept>

namespace dds {

namespace {
// A global function pointer to hold the registered creator.
using StackCreator = std::function<std::unique_ptr<IDdsStack>()>;
StackCreator& Creator() {
    static StackCreator creator;
    return creator;
}
}  // namespace

std::unique_ptr<IDdsStack> create_dds_stack() {
    auto& creator = Creator();
    if (creator) {
        return creator();
    }
    return nullptr;
}

void register_dds_stack_creator(std::function<std::unique_ptr<IDdsStack>()> creator) {
    auto& registered = Creator();
    if (registered != nullptr) {
        throw std::logic_error("Multiple DDS stack implementations linked. Only one is allowed.");
    }
    registered = std::move(creator);
}

}  // namespace dds
