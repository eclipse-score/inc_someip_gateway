# *******************************************************************************
# Copyright (c) 2026 Contributors to the Eclipse Foundation
#
# See the NOTICE file(s) distributed with this work for additional
# information regarding copyright ownership.
#
# This program and the accompanying materials are made available under the
# terms of the Apache License Version 2.0 which is available at
# https://www.apache.org/licenses/LICENSE-2.0
#
# SPDX-License-Identifier: Apache-2.0
# *******************************************************************************

cc_test(
    name = "callback_drain_test",
    srcs = [
        "CallbackDrainTest.cpp",
    ],
    linkstatic = True,
    deps = [
        "//score/dds_gateway/include/ddsd:callback_drain_header",
        "@googletest//:gtest_main",
    ],
)

cc_test(
    name = "admin_topic_builder_test",
    srcs = [
        "Mocks.h",
        "AdminTopicBuilderTest.cpp",
    ],
    linkstatic = True,
    deps = [
        "//score/dds_gateway/src/ddsd/admin:Admin_topic_lib",
        "@googletest//:gtest_main",
    ],
)

cc_test(
    name = "ddsd_test",
    srcs = [
        "Mocks.h",
        "DdsdTopologyTest.cpp",
        "DdsPublishServiceTest.cpp",
        "DdsServiceAvailabilityRegistryTest.cpp",
        "DdsSubscribeServiceTest.cpp",
        "DdsStackFactoryRegistrationTest.cpp",
        "AdminTopicCodecTest.cpp",
        "AdminTopicBuilderTest.cpp",
        "AdminTopicPublisherTest.cpp",
        "AdminTopicSubscriberTest.cpp",
    ],
    linkstatic = True,
    deps = [
        "//score/dds_gateway/src/ddsd:ddsd_lib",
        "//score/dds_gateway/src:dds_core",
        "//score/dds_gateway/src/ddsd/adapter/cyclonedds:cyclonedds_adapter_lib",
        "//score/dds_gateway/src/ddsd/admin:Admin_topic_lib",
        "@cyclonedds//:ddsc",
        "@googletest//:gtest_main",
    ],
)
