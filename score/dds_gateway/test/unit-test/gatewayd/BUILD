load("//quality/unit_testing:unit_testing.bzl", "cc_unit_test")

cc_unit_test(
    name = "gatewayd_test",
    srcs = [
        "ConfigParserTest.cpp",
        "DynamicSerializerTest.cpp",
        "GatewayRuntimeTest.cpp",
        "LocalServiceInstanceTest.cpp",
        "LocalServiceManagerTest.cpp",
        "TransportConfigTest.cpp",
        "TypeCompilerTest.cpp",
    ],
    deps = [
        "//score/dds_gateway/src/gatewayd:gatewayd_lib",
        "//score/dds_gateway/include/gatewayd:gatewayd_new_headers",
        "//score/dds_gateway/include/network:GatewayTransport_headers",
        "//score/dds_gateway/include/types:type_registry_headers",
        "//score/dds_gateway/src/types:type_registry_lib",
        "//score/dds_gateway/src/configparser:configparser_lib",
        "//score/dds_gateway/include/configparser:configparser_headers",
        "@score_baselibs//score/json:json_parser",
    ],
)
