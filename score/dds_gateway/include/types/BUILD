load("@rules_cc//cc:defs.bzl", "cc_library")
cc_library(
    name = "dds_types_lib",
    hdrs = [
        "CdrByteOrder.h",
        "DynamicType.h",
        "IDataType.h",
        "GatewayTypes.h",
        "TypeHelpers.h",
    ],
    visibility = ["//visibility:public"],
)
cc_library(
    name = "type_registry_header",
    hdrs = [
        "TypeRegistry.h",
    ],
    visibility = ["//visibility:public"],
    deps = [
        ":dds_types_lib",
        "@score_baselibs//score/result",
    ],
)
cc_library(
    name = "type_registry_headers",
    hdrs = [
        "TypeRegistry.h",
        "TypeCompiler.h",
        "TypeRegistryBuilder.h",
    ],
    visibility = ["//visibility:public"],
    deps = [
        ":dds_types_lib",
        "//score/dds_gateway/src/configparser:configparser_lib",
    ]
)
