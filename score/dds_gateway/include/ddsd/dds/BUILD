load("@rules_cc//cc:defs.bzl", "cc_library")
cc_library(
    name = "dds_interfaces",

    hdrs = [
        "DdsStatus.h",
        "IDataType.h",
        "IDdsParticipant.h",
        "IDdsPublisher.h",
        "IDdsStack.h",
        "IDdsSubscriber.h",
        "ISerializedSampleSink.h",
        "IDdsTopic.h",
        "IDdsQOS.h",
    ],
    deps = [
        "@score_communication//score/mw/com:com",
    ],
    includes = ["include"],

    visibility = ["//visibility:public"],
)
cc_library(
    name = "dds_types_lib",
    hdrs = ["IDataType.h"],
    includes = [
        "..",
    ],
    visibility = ["//visibility:public"],
    deps = [
        "@score_communication//score/mw/com:com",
    ],
)