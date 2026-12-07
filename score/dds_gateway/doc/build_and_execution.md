# Build and execution

From repository root:

```sh
bazel build //score/dds_gateway/src/ddsd:ddsd //score/dds_gateway/src/gatewayd:gatewayd
bazel-bin/score/dds_gateway/src/ddsd/ddsd gateway.json
bazel-bin/score/dds_gateway/src/gatewayd/gatewayd gateway.json mw_com_config.json
```
Run daemons in separate terminals. DDSD requires exactly one configuration argument; Gatewayd accepts an optional mw::com manifest (otherwise default ./etc/mw_com_config.json). Stop with SIGINT or SIGTERM. Commands are derived from BUILD and main sources, not executed here.

## Implementation references

- [`src/ddsd/BUILD`](../src/ddsd/BUILD)
- [`src/gatewayd/BUILD`](../src/gatewayd/BUILD)
- [`src/ddsd/main.cpp`](../src/ddsd/main.cpp)
- [`src/gatewayd/main.cpp`](../src/gatewayd/main.cpp)
