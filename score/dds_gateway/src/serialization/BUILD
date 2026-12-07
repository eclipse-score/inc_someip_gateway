load("@rules_cc//cc:defs.bzl", "cc_library")
cc_library(
    name = "serialization_lib",
    srcs = ["DynamicSerializer.cpp"],
    visibility = ["//visibility:public"],
    deps = [
        "//score/dds_gateway/include/error:ddsgwerror_lib",
        "//score/dds_gateway/include/gatewayd/serialization:serialization_headers",
        "//score/dds_gateway/include/types:dds_types_lib",
        "//score/dds_gateway/include/types:type_registry_headers",
        "@score_baselibs//score/result", 
        "@score_communication//score/mw/com:com",  
    ],
)
