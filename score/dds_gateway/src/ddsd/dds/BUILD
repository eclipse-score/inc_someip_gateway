load("@rules_cc//cc:defs.bzl", "cc_library")
cc_library(
    name = "dds_factory_lib",
    srcs = [
        "DdsStackFactory.cpp", # This file is in score/dds_gateway/src/dds
    ],
    hdrs = [
        "//score/dds_gateway/include/ddsd/dds/factory:dds_factory_headers",
    ],
    deps = [
        "//score/dds_gateway/include/ddsd/dds/adapter/cyclonedds:cyclonedds_adapter_headers",
        "//score/dds_gateway/include/ddsd/dds/factory:dds_factory_headers",
        "//score/dds_gateway/include/gatewayd/serialization:serializer_headers",
        "//score/dds_gateway/src/ddsd/adapter/cyclonedds:cyclonedds_adapter_lib",

    ],
    visibility = ["//visibility:public"],
)
