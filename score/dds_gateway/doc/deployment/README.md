# Deployment

Use matching gateway JSON for both local processes and a matching mw::com manifest for Gatewayd. DDS peers must agree on topic, domain and wire datatype. See single ECU and multi ECU notes; deployment commands are not runtime validated.

## Implementation references

- [`src/configparser/ConfigParser.cpp`](../../src/configparser/ConfigParser.cpp)
- [`src/gatewayd/main.cpp`](../../src/gatewayd/main.cpp)

## Related documents

- [docker deployment](docker_deployment.md)
- [multi ecu](multi_ecu.md)
- [single ecu](single_ecu.md)

## Target platforms

Linux and QNX are target platforms. The supplied examples describe Linux deployment; QNX-specific startup, shared-memory permissions and toolchain validation are not established by the supplied implementation evidence.
