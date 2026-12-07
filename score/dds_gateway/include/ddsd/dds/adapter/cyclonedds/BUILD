load("@rules_cc//cc:defs.bzl", "cc_library")
cc_library(
    name = "cyclonedds_adapter_headers",

    hdrs = [
        "CycloneDdsDataReader.h",
        "CycloneDdsDispatcher.h",
        "CycloneDdsParticipant.h",
        "CycloneDdsStack.h",
        "CycloneDdsTopic.h",
        "CycloneDdsDataWriter.h",
        "CycloneDdsPublisher.h",
        "CycloneDdsSubscriber.h",
    ],

    includes = ["include"],

    deps = [
        "//score/dds_gateway/include/ddsd:callback_drain_header",
        "//score/dds_gateway/include/ddsd/dds:dds_interfaces",
        "@cyclonedds//:ddsc",
    ],

    visibility = ["//visibility:public"],
)
