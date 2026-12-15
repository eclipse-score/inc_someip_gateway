<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# DDS Gateway Examples

This directory contains everything needed to build and run an end-to-end multi-service DDS Gateway demonstration across two simulated ECUs.

## Directory Structure

```
examples/
├── sample_apps/         # Source code and Bazel build targets for sample applications
│   ├── door_publisher.cpp
│   ├── door_subscriber.cpp
│   ├── window_publisher.cpp
│   ├── window_subscriber.cpp
│   ├── dds_publisher.cpp
│   ├── dds_subscriber.cpp
│   ├── mwcom_publisher.cpp
│   ├── mwcom_subscriber.cpp
│   ├── interface.h
│   ├── etc/             # Runtime config templates
│   └── BUILD
│
├── docker_simulation/   # Multi-container 2-ECU simulation environment
│   ├── Dockerfile
│   ├── docker-compose.yml
│   ├── docker_dds.xml
│   ├── ecu_logging_config.json
│   ├── gateway_config_ecu1.json
│   ├── gateway_config_ecu2.json
│   ├── mw_com_config.json
│   ├── mw_com_config_ddsd_ipc.json
│   └── README.md
│
└── README.md            # This guide
```

---

## Workflow: Build & Run

To keep the repository lightweight, compiled binaries are **not** committed to version control. Instead, the workflow consists of two simple steps:

1. **Build** the daemons and sample applications from source in the repository root.
2. **Copy** the compiled binaries into `docker_simulation/`.
3. **Run** the containers and launch the applications.

---

### Step 1: Build the Binaries

From the workspace root (`inc_someip_gateway/`), build the DDS daemon, Gateway daemon, and sample applications:

```bash
# 1. Build the DDS Daemon (ddsd)
bazel build //score/dds_gateway/src/ddsd:ddsd

# 2. Build the Gateway Daemon (gatewayd)
bazel build //score/dds_gateway/src/gatewayd:gatewayd

# 3. Build the sample applications (door & window publishers/subscribers)
bazel build //score/dds_gateway/examples/sample_apps:all
```

---

### Step 2: Move the Binaries to `docker_simulation`

Copy the built binaries from `bazel-bin/` into the `docker_simulation/` directory:

```bash
cp bazel-bin/score/dds_gateway/src/ddsd/ddsd \
   bazel-bin/score/dds_gateway/src/gatewayd/gatewayd \
   bazel-bin/score/dds_gateway/examples/sample_apps/door_publisher \
   bazel-bin/score/dds_gateway/examples/sample_apps/door_subscriber \
   bazel-bin/score/dds_gateway/examples/sample_apps/window_publisher \
   bazel-bin/score/dds_gateway/examples/sample_apps/window_subscriber \
   score/dds_gateway/examples/docker_simulation/
```

---

### Step 3: Run the Simulation

Navigate to the `docker_simulation/` directory and start the environment:

```bash
cd score/dds_gateway/examples/docker_simulation
docker compose up -d
```

Follow the detailed instructions in [`docker_simulation/README.md`](docker_simulation/README.md) to start the daemons and applications on each simulated ECU (`ecu1_sender` and `ecu2_receiver`).
