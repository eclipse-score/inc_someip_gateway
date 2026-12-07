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

#include "score/dds_gateway/include/ddsd/dds/adapter/cyclonedds/CycloneDdsStack.h"
#include "score/dds_gateway/include/ddsd/dds/factory/DdsStackFactory.h"

namespace dds::cyclonedds {

struct CycloneDdsStackRegistrar
{
    CycloneDdsStackRegistrar()
    {
        dds::register_dds_stack_creator(
            []() -> std::unique_ptr<dds::IDdsStack> {
                return std::make_unique<CycloneDdsStack>();
            });
    }
};

// ⭐ GLOBAL STATIC OBJECT — runs before main()
static CycloneDdsStackRegistrar g_registrar;


} // namespace
