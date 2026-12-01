# *******************************************************************************
# Copyright (c) 2024 Contributors to the Eclipse Foundation
#
# See the NOTICE file(s) distributed with this work for additional
# information regarding copyright ownership.
#
# This program and the accompanying materials are made available under the
# terms of the Apache License Version 2.0 which is available at
# https://www.apache.org/licenses/LICENSE-2.0
#
# SPDX-License-Identifier: Apache-2.0
# *******************************************************************************

project = "SOME/IP Gateway"
project_url = "https://eclipse-score.github.io/inc_someip_gateway/"
version = "0.1"

extensions = ["score_sphinx_bundle"]

required_in_id = ["gatewayd", "socom", "gib", "serializer", "someipd"]

# Repository for source-only Open SOME/IP references. The pinned commit is
# read from MODULE.bazel by the requirements generator.
SPEC_REPO = "https://github.com/some-ip-com/open-someip-spec"

# Existing component requirements also reference communication-module feature
# requirements (``feat_req__com__*``), which are not part of the Open SOME/IP
# import. Keep suppressing unresolved links for those external references.
suppress_warnings = ["needs.link_outgoing"]
