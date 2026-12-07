load("@rules_cc//cc:defs.bzl", "cc_library")
cc_library(
    name = "Admin_topic_headers",

    hdrs = [
        "AdminTopicBuilder.h",
        "AdminTopicTypes.h",
        "AdminTopicCodec.h",
        "AdminTopicPublisher.h",
        "AdminTopicSchema.h",
        "AdminTopicSubscriber.h",
        "DdsServiceAvailabiltyRegistry.h"
    ],

    includes = ["include"],

    deps = [
        "//score/dds_gateway/include/ddsd/dds:dds_interfaces",
        "//score/dds_gateway/include/ddsd:Ddsd_headers",
    ],

    visibility = ["//visibility:public"],
)
