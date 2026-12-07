load("@rules_cc//cc:defs.bzl", "cc_library")
cc_library(
    name = "configparser_lib",
    srcs = ["ConfigParser.cpp"],
    includes = [".."],
    visibility = ["//visibility:public"],
    deps = [
        "@score_baselibs//score/json",
        "@score_baselibs//score/result",
        "//score/dds_gateway/include/ddsd/dds:dds_interfaces",
        "//score/dds_gateway/include/types:dds_types_lib",
        "//score/dds_gateway/include/configparser:configparser_headers",
        "//score/dds_gateway/include/error:ddsgwerror_lib",
    ],
)
