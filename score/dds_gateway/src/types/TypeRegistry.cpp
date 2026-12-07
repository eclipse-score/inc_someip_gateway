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
#include "score/dds_gateway/include/types/TypeRegistry.h"
#include "score/dds_gateway/include/types/DynamicType.h"
#include "score/dds_gateway/include/error/DdsGwError.h"

namespace dds_gateway::dds {

score::Result<void> TypeRegistry::Add(std::unique_ptr<DynamicType> type) {
    if (!type) {
        return score::MakeUnexpected(::dds::DdsGwError::NullPointerArgument);
    }
    std::string id{type->Id()};
    if (id.empty()) {
        return score::MakeUnexpected(::dds::DdsGwError::BadParameter);
    }
    if (types_.find(id) != types_.end()) {
        return score::MakeUnexpected(::dds::DdsGwError::DuplicateTypeRegistration);
    }
    types_.emplace(std::move(id), std::move(type));
    return {};
}

const IDataType* TypeRegistry::Find(std::string_view type_id) const noexcept {
    auto it = types_.find(type_id);
    if (it != types_.end()) {
        return it->second.get();
    }
    return nullptr;
}

std::size_t TypeRegistry::Size() const noexcept {
    return types_.size();
}

std::size_t TypeRegistry::MaxCdrSize() const noexcept {
    return max_cdr_size_;
}

void TypeRegistry::SetMaxCdrSize(std::size_t size) noexcept {
    max_cdr_size_ = size;
}

} // namespace dds_gateway::dds
