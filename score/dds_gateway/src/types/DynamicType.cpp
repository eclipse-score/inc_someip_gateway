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
#include "score/dds_gateway/include/types/DynamicType.h"

namespace dds_gateway::dds {

DynamicType::DynamicType(
    std::string id,
    std::string name,
    std::string dds_type_name,
    DataRepresentation representation,
    std::size_t alignment,
    std::vector<DynamicMember> members,
    TypeSizeBounds bounds)
    : id_(std::move(id))
    , name_(std::move(name))
    , dds_type_name_(std::move(dds_type_name))
    , representation_(representation)
    , alignment_(alignment)
    , members_(std::move(members))
    , bounds_(bounds)
{
}

std::string_view DynamicType::Id() const noexcept {
    return id_;
}

std::string_view DynamicType::Name() const noexcept {
    return name_;
}

std::string_view DynamicType::DdsTypeName() const noexcept {
    return dds_type_name_;
}

DataRepresentation DynamicType::DefaultRepresentation() const noexcept {
    return representation_;
}

std::size_t DynamicType::Alignment() const noexcept {
    return alignment_;
}

const TypeSizeBounds& DynamicType::SizeBounds() const noexcept {
    return bounds_;
}

const std::vector<DynamicMember>& DynamicType::Members() const noexcept {
    return members_;
}

} // namespace dds_gateway::dds
