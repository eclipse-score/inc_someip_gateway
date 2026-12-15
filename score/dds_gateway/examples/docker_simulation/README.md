<!-- ----------------------------------------------------------------------------
  Copyright (c) 2026 Contributors to the Eclipse Foundation

  See the NOTICE file(s) distributed with this work for additional
  information regarding copyright ownership.

  This program and the accompanying materials are made available under the
  terms of the Apache License Version 2.0 which is available at
  https://www.apache.org/licenses/LICENSE-2.0

  SPDX-License-Identifier: Apache-2.0
----------------------------------------------------------------------------- -->

# Multi-Service DDS Gateway Example

This example demonstrates how to run a multi-service communication setup using the DDS Gateway across two simulated ECUs (`ecu1_sender` and `ecu2_receiver`) via Docker.

## Prerequisites
- Ensure you have Docker and Docker Compose installed.
- Build the required binaries (`ddsd`, `gatewayd`, and the scenario publishers/subscribers) or copy them into this folder.
- Navigate to the following directory before running the commands below:
  ```bash
  cd score/dds_gateway/examples/docker_simulation
  ```

## Execution Steps

*Note: Since the following commands use the `-it` (interactive) flag and run continuously, you will need to open a **separate terminal window or tab** for each step.*

### 1. Start the Docker Environment
Bring up the simulated ECUs using Docker Compose:
```bash
docker compose up
```
*(Tip: You can use `docker compose up -d` to run it in the background.)*

### 2. Start the DDS Daemons (`ddsd`)
Run the DDS daemon on both ECUs to handle underlying DDS communication:
```bash
docker exec -it ecu1_sender   ./ddsd gateway_config_ecu1.json
docker exec -it ecu2_receiver ./ddsd gateway_config_ecu2.json
```

### 3. Start the Gateway Daemons (`gatewayd`)
Run the Gateway daemon on both ECUs to route traffic appropriately:
```bash
docker exec -it ecu1_sender   ./gatewayd gateway_config_ecu1.json mw_com_config.json
docker exec -it ecu2_receiver ./gatewayd gateway_config_ecu2.json mw_com_config.json
```

### 4. Start the Subscribers (Receiver)
Initialize the door and window subscribers on `ecu2` so they are ready to receive data:
```bash
docker exec -it ecu2_receiver ./door_subscriber   mw_com_config.json
docker exec -it ecu2_receiver ./window_subscriber mw_com_config.json
```

### 5. Start the Publishers (Sender)
Finally, start the publishers on `ecu1` to begin sending data to the subscribers:
```bash
docker exec -it ecu1_sender   ./door_publisher   mw_com_config.json
docker exec -it ecu1_sender   ./window_publisher mw_com_config.json
```

If everything is configured correctly, your subscriber terminals will begin logging the incoming messages broadcasted from the `ecu1` publishers.

## Testing Service Discovery (Simulating Crashes)

If we need to simulate the behaviour of `ddsd` or `gatewayd` crashing to test service discovery, shell into the container using:
```bash
docker exec -it ecu1_sender /bin/bash
# or
docker exec -it ecu2_receiver /bin/bash
```

Then execute:
```bash
killall -9 ddsd
killall -9 gatewayd
```
