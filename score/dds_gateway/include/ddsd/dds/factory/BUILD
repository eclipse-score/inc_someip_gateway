load("@rules_cc//cc:defs.bzl", "cc_library")
cc_library(
    name = "dds_factory_headers",

    hdrs = [
        "DdsStackFactory.h",
    ],

    includes = ["include"],

    deps = [
        "//score/dds_gateway/include/ddsd/dds:dds_interfaces",
    ],

    visibility = ["//visibility:public"],
)
