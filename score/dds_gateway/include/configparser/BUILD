load("@rules_cc//cc:defs.bzl", "cc_library")
cc_library(
    name = "configparser_headers",
    hdrs = [
        "Config.h",
        "ConfigParser.h",
    ],
    includes = ["../.."],
    visibility = ["//visibility:public"],
    deps = [
        "@score_baselibs//score/result",
        "//score/dds_gateway/include/runtime:runtime_capacity_header",
        "//score/dds_gateway/include/network:GatewayTransport_headers",
        "//score/dds_gateway/include/types:dds_types_lib",
    ],
)
