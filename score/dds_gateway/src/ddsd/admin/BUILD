load("@rules_cc//cc:defs.bzl", "cc_library")
cc_library(
    name = "Admin_topic_lib",
    srcs = [
        "AdminTopicBuilder.cpp",
        "AdminTopicCodec.cpp",
        "AdminTopicPulisher.cpp",
        "AdminTopicSubscriber.cpp",
        "DdsServiceAvailabilityRegistry.cpp"
    ],
    hdrs = [
        "//score/dds_gateway/include/ddsd/dds/factory:dds_factory_headers",
    ],
    deps = [
        "//score/dds_gateway/include/ddsd/admin:Admin_topic_headers",
        "//score/dds_gateway/src/configparser:configparser_lib",
        "//score/dds_gateway/src/types:type_lib",
        "//score/dds_gateway/src/types:type_registry_lib",
        "//score/dds_gateway/include/error:ddsgwerror_lib",
    ],
    visibility = ["//visibility:public"],
)