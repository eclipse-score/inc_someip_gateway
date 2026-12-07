load("//quality/unit_testing:unit_testing.bzl", "cc_unit_test")

cc_unit_test(
    name = "native_abi_test",
    srcs = ["NativeAbiTest.cpp"],
    copts = ["-I."],
    deps = [
        "//score/dds_gateway/src/types:type_lib",
        "//score/dds_gateway/src/types:type_registry_lib",
        "//score/dds_gateway/src/serialization:serialization_lib",
        "//score/dds_gateway/include/types:dds_types_lib",
        "//score/dds_gateway/include/types:type_registry_headers",
        "//score/dds_gateway/include/gatewayd/serialization:serialization_headers",
        "@score_baselibs//score/json:json_parser",
        "@score_communication//score/mw/com:com",
    ],
)
