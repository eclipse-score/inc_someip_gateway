load("@rules_cc//cc:defs.bzl", "cc_library")
cc_library(
    name = "GatewayTransport_headers",
    hdrs = [
        "GatewayTransport.h",
        "IAvailabilitySender.h",
        "ISocomControl.h",
        "TransportConfig.h",
        "TransportReceiver.h",
        "TransportSender.h",
        "TransportSample.h",
    ],
    includes = ["../.."],
    visibility = ["//visibility:public"],
    deps = [
        "//score/dds_gateway/include/runtime:runtime_capacity_header",
        "//score/dds_gateway/include/types:dds_types_lib",
        "//score/dds_gateway/include/types:type_registry_header",
        "@score_baselibs//score/result",
        "//score/socom",
    ],
)
cc_library(
    name = "SocomTransport_headers",
    hdrs = [
        "SocomTransport.h",
    ],
    includes = ["../.."],
    visibility = ["//visibility:public"],
    deps = [
        ":GatewayTransport_headers",
        "//score/gateway_ipc_binding:gateway_ipc_binding_mw_com",
        "//score/socom",
    ],
)
