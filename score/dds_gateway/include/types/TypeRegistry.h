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
#ifndef DDS_GATEWAY_TYPES_TYPE_REGISTRY_H
#define DDS_GATEWAY_TYPES_TYPE_REGISTRY_H

#include "score/dds_gateway/include/types/DynamicType.h"

#include "score/result/result.h"

#include <cstddef>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>

namespace dds_gateway::dds {

/**
 * @brief Sole owner of all compiled datatypes.
 *
 * Built once before middleware startup.
 *
 * Both local and remote service instances borrow
 * const IDataType* pointers from this registry.
 *
 * No registry lookups are required per sample.
 */
class TypeRegistry final {
public:
    TypeRegistry() = default;
    ~TypeRegistry() = default;

    TypeRegistry(const TypeRegistry&) = delete;
    TypeRegistry& operator=(const TypeRegistry&) = delete;

    TypeRegistry(TypeRegistry&&) = default;
    TypeRegistry& operator=(TypeRegistry&&) = default;

    /**
     * @brief Transfer ownership of one compiled type.
     *
     * Reject null pointers and duplicate or empty IDs.
     *
     * Only BuildTypeRegistry calls this during startup.
     */
    score::Result<void> Add(
        std::unique_ptr<DynamicType> type);

    /**
     * @brief Borrow a compiled datatype.
     *
     * Returns nullptr when the ID is unknown.
     *
     * The pointer remains valid while this registry
     * owns the corresponding DynamicType.
     */
    const IDataType* Find(
        std::string_view type_id)
        const noexcept;

    std::size_t Size() const noexcept;

    /**
     * @brief Return the maximum CDR serialized size across
     * registered types (maximum of local and remote).
     *
     * Used to initialize the IPC transport slot size.
     */
    std::size_t MaxCdrSize() const noexcept;

    std::size_t GetMaxCdrSize() const noexcept {
        return MaxCdrSize();
    }

    /**
     * @brief Set the maximum CDR serialized size across
     * registered types.
     */
    void SetMaxCdrSize(std::size_t size) noexcept;

private:
    std::map<
        std::string,
        std::unique_ptr<DynamicType>,
        std::less<>>
        types_;
    
    std::size_t max_cdr_size_{0};
};

} // namespace dds_gateway::dds

namespace dds_gateway::config {
    struct ParsedConfig;
}

namespace dds_gateway::service {
    using TypeRegistry = ::dds_gateway::dds::TypeRegistry;
    score::Result<TypeRegistry> BuildTypeRegistry(const config::ParsedConfig& config);
}

namespace dds {
    using TypeRegistry = ::dds_gateway::dds::TypeRegistry;
}

namespace dds::service {
    using TypeRegistry = ::dds_gateway::dds::TypeRegistry;
}

namespace service {
    using TypeRegistry = ::dds_gateway::dds::TypeRegistry;
}

#endif // DDS_GATEWAY_TYPES_TYPE_REGISTRY_H
