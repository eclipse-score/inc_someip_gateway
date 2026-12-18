# *******************************************************************************
# Copyright (c) 2026 Contributors to the Eclipse Foundation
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
"""Apply a per-stack list of known failures to collected tests."""

import pytest


def apply_known_failures(items: list[pytest.Item], known: dict[str, str]) -> None:
    """Mark each test listed in ``known`` as a strict xfail with its reason.

    ``known`` maps the pytest node id without its directory (``file.py::Class::test``,
    ``file.py::test`` outside a class, with a ``[param]`` id if parametrized) to the reason text. An entry
    whose file was collected but matches no test is a usage error. Entries for
    files that were not collected are ignored.
    """
    matched = set()
    for item in items:
        key = item.path.name + "::" + item.nodeid.split("::", 1)[1]
        if key in known:
            item.add_marker(pytest.mark.xfail(strict=True, reason=known[key]))
            matched.add(key)
    collected_files = {item.path.name for item in items}
    stale = [key for key in known if key.split("::", 1)[0] in collected_files and key not in matched]
    if stale:
        raise pytest.UsageError("Known failures entries match no test: " + ", ".join(stale))
