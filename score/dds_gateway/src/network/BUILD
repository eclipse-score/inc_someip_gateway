load("@rules_cc//cc:defs.bzl", "cc_library")

# SOCom + Gateway IPC binding transport between gatewayd and ddsd.
# See dds_gateway/docs/socom-transport-guide.md.
cc_library(
    name = "SocomTransport",
    srcs = [
        "SocomTransport.cpp",
        "TransportSample.cpp"
        ],
    visibility = ["//visibility:public"],
    deps = [
        "//score/dds_gateway/include/configparser:configparser_headers",  # ServiceGroup, read by PrepareStorage()
        "//score/dds_gateway/include/error:ddsgwerror_lib",
        "//score/dds_gateway/include/network:SocomTransport_headers",
        "@score_baselibs//score/language/futurecpp",  # score/assert.hpp: precondition checks
        "@score_baselibs//score/mw/log",
        "@score_baselibs//score/result",
        "@score_baselibs//score/json:json_parser",
        "@score_communication//score/message_passing",
        "@score_communication//score/mw/com:com",  # Config.h includes mw::com's DataTypeMetaInfo
        "//score/gateway_ipc_binding:gateway_ipc_binding_mw_com",
        "//score/socom",
    ],
)
