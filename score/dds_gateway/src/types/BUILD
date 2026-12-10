load("@rules_cc//cc:defs.bzl", "cc_library")
cc_library(
    name = "type_lib",
    srcs = [
        "DynamicType.cpp",
        "TypeCompiler.cpp",
    ], 
    visibility = ["//visibility:public"],
    deps = [
        "//score/dds_gateway/include/types:dds_types_lib",
        "//score/dds_gateway/include/types:type_registry_headers",
        "//score/dds_gateway/include/ddsd/dds:dds_interfaces",
        "@score_baselibs//score/result", 
        "@score_baselibs//score/json:json_parser",
        "//score/dds_gateway/include/error:ddsgwerror_lib",
    ],
)
cc_library(
    name = "type_registry_lib",
    srcs = ["TypeRegistry.cpp", "TypeRegistryBuilder.cpp"], 
    visibility = ["//visibility:public"],
    deps = [
        "//score/dds_gateway/include/types:type_registry_headers",
        "//score/dds_gateway/include/configparser:configparser_headers",
        "//score/dds_gateway/include/runtime:runtime_capacity_header",
        ":type_lib",
        "@score_baselibs//score/result", 
        "//score/dds_gateway/include/error:ddsgwerror_lib",
    ],
)
