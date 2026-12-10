load("@rules_cc//cc:defs.bzl", "cc_library")
cc_library(
    name = "dds_core",

    # This library now groups the concrete implementations.

    deps = [
        "//score/dds_gateway/src/ddsd/dds:dds_factory_lib",
    ],

    visibility = ["//visibility:public"],
)
