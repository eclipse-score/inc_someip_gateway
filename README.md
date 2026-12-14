<!--
*******************************************************************************
Copyright (c) 2026 Contributors to the Eclipse Foundation

See the NOTICE file(s) distributed with this work for additional
information regarding copyright ownership.

This program and the accompanying materials are made available under the
terms of the Apache License Version 2.0 which is available at
https://www.apache.org/licenses/LICENSE-2.0

SPDX-License-Identifier: Apache-2.0
*******************************************************************************
-->

# SOME/IP Gateway

The gateway is divided into a gateway daemon (gatewayd) which contains the network-independent logic (payload serialization, etc.) and the SOME/IP daemon (someipd) which binds to the concrete SOME/IP stack.
The IPC interface between the gatewayd and the someipd serves as isolation boundary between ASIL and QM context and also allows to replace the network stack without touching the main gateway logic.

![SOME/IP Gateway Architecture](docs/architecture/score-someip-car-window-overview.drawio.png)


---

## 🚀 Getting Started

### Clone the Repository

```sh
git clone https://github.com/eclipse-score/inc_someip_gateway.git
cd inc_someip_gateway
```

## Coverage report

A code coverage report can be generated for the `score` package using the following command:

```sh
bazel coverage //... --build_tests_only
bazel run @score_coverage//:generate_coverage_html -- --archive-dir coverage-report
bazel run //:docs
```

The HTML report is stored at `coverage_linux/index.html`. The archive directory
also provides plain LCOV at `coverage-report/coverage_report.dat`, which the docs
build reads to display line and branch coverage on each component Need. Generate
coverage before building the docs (or starting live preview). Without this file,
the docs show missing coverage data. The measurements are raw LCOV coverage;
coverage justifications are not applied to the values shown in the docs.

## Quality pack

Requirements traceability is produced by the documentation build. Run the tests
first: the docs build reads `bazel-testlogs` to link each requirement to the
tests that verify it.

```sh
bazel test //:unit_tests //:component_tests
bazel run //:docs
```

This generates:

- `_build/index.html` — documentation, showing the source-code and test
  links on each requirement
- `_build/needs.json` — the requirements model
- `_build/metrics.json` — traceability metrics

To print the traceability summary on the command line:

```sh
bazel run //:traceability_gate -- --metrics-json "$PWD/_build/metrics.json"
```

CI runs the same gate on every pull request with thresholds attached, and
posts the summary as a sticky comment — see
`.github/workflows/quality_pack_comment.yml`.

### Start the daemons

Start the daemons in this order:

```sh
bazel run //score/gatewayd:gatewayd_example
```

and in a separate terminal

```sh
bazel run //score/someipd:someipd_example
```

### Integration tests

For current Bazel-based integration testing backends (Linux QEMU, and QNX QEMU) and defaults, see [quality/README.md](quality/README.md).

## Imported Open SOME/IP requirements

The docs build imports metadata-only stakeholder requirements from the pinned
Open SOME/IP specification. The upstream license is Community-Spec-1.0, not
Apache-2.0: do not copy its requirement titles or prose into this repository.

- **IDs:** `stkh_req__extspec__<part>_<number>`, where `<part>` comes from the
  upstream ID `feat_req_<part>_<number>` (e.g. `someip` or `someipsd`). Browse
  them, with links to the upstream source line, at
  `_build/requirements/extspec/index.html`
  after running `bazel run //:docs`.
- **Allowed links:** feature requirements may reference an imported need with
  `:derived_from:`. Component requirements may only derive from feature
  requirements. Tests link to imported needs with `fully_verifies` or
  `partially_verifies`. The metamodel in `score_docs_as_code` is authoritative.
- **Pin:** `MODULE.bazel` is the single source of truth for the upstream commit
  and archive integrity. The generated source links read the commit from the
  archive URL and `strip_prefix`; no duplicate commit pin is maintained.
- **Update:** run
  `python3 tools/extneeds/update_open_someip_spec.py <40-character-commit>`.
  It downloads the archive to compute `integrity` (pass `--integrity` to supply
  it instead), updates the archive pin in `MODULE.bazel`, then builds and checks
  the docs. Add
  `--verify-source-links` to also verify the generated line numbers and IDs
  against the fetched sources, and `--bazel-arg=<option>` (repeatable) to pass
  extra Bazel options.


## 📝 Configuration

### Daemon Config Schema Validation

`gatewayd` is configured using a flatbuffer binary file generated from a JSON file. It sends that configuration to `someipd` at runtime. We provide a JSON schema which helps when editing the JSON file, and can also be used to validate it.

#### Configuration Schema

The JSON schema for the configuration is located at:

```bash
score/config/mw_someip_config.schema.json
```

This schema defines the expected properties, data types, and constraints for a valid JSON configuration file to be used for flatbuffer generation.

#### Generate Configuration Binary

To generate a someip config binary for your project, add the following to your `BUILD.bazel` file:

```bash
load("@score_someip_gateway//bazel/tools:someip_config.bzl", "generate_someip_config_bin")
generate_someip_config_bin(
    name = "<generation_rule_name>",
    json = "//<package>:<path_to_config_json>",
    output = "<path_to_config>/<name_of_config>.bin",
)
```

You can then either use it as a runfile dependency for a run target:

```bash
generate_someip_config_bin(
    name = "someipd_config",
    ...
)

native_binary(
    name = "gatewayd",
    src = "@score_someip_gateway//score/gatewayd",
    args = [
        "--configuration",
        "$(rootpath :someipd_config)",
        "--service_instance_manifest",
        "$(rootpath etc/mw_com_config.json)",
    ],
    data = [
        "etc/mw_com_config.json",
        ":someipd_config",
    ],
)
```

Or you can manually generate the flatbuffer binary with the following command:

```bash
bazel build //:someipd_config # if the macro has been added to root BUILD.bazel
```

On success you can retrieve the generated flatbuffer binary from `bazel-bin/`. Check the success message for the exact path.


#### Configuration Validation

When using the `generate_someip_config_bin` macro a validation test is automatically generated to validate the schema json against the schema. This can be executed via:

```bash
bazel test //:<generation_rule_name>_test # if the macro has been added to root BUILD.bazel
```


## QNX Build

The QNX SDP package is a private GitHub release asset of `eclipse-score/qnx_sdp_pkg`.
Bazel needs a GitHub token with read access to it, provided as `SCORE_GITHUB_TOKEN`, `GITHUB_TOKEN` or `GH_TOKEN`, or as a `.netrc` entry for `api.github.com` or `github.com`.
The download also needs `python3` on the host.
The myQNX credentials are no longer used for the SDP download.
You can use an extension like `pomdtr.secrets` to manage the secrets or inject them via environment.

The QNX toolchain is automatically downloaded when building for QNX.
Without access to the private package, build your own SDP and add `common --override_repository=qnx_sdp_8_0_5_pkg=<absolute path>` to your user `~/.bazelrc`.
See [Use your own SDP](https://github.com/eclipse-score/bazel_cpp_toolchains/blob/main/docs/consumers/qnx_integration.md#use-your-own-sdp) for the steps.

Make sure your qnx license file is available as `/opt/score_qnx/license/licenses` (e.g. by copying it from your `~/.qnx/license/licenses`)

If you use a license server then add the following in in your `~/.bazelrc`:

    common --action_env=QNXLM_LICENSE_FILE=<port>@<license_server_host>

> :warning: Getting license from server not yet supported within devcontainer. Need to figure out how to adjust user & hostname properly.


## Static code analysis

clang-tidy and ruff are used for static code analysis. clang-tidy is used for C/C++ code and ruff is used for Python code.
We use the same code as [Eclipse SCORE Communication](https://github.com/eclipse-score/communication/blob/5c22c564320afa3d37a1129b827f79c93367edbd/quality/quality.md#clang-tidy), but the targets are in `//tools/lint`:

    bazel run //tools/lint:clang-tidy.check
    bazel run //tools/lint:ruff.check

The `.fix` variants (`clang-tidy.fix`, `ruff.fix`) apply the fixes.
