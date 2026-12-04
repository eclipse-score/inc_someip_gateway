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
"""Read and update the Open SOME/IP archive pin in MODULE.bazel."""

import re

ARCHIVE_BLOCK_PATTERN = re.compile(r"(?ms)^download_archive\(\n.*?^\)$")
ARCHIVE_NAME_PATTERN = re.compile(r'(?m)^\s*name\s*=\s*"open_someip_spec"\s*,?\s*$')
BLOCK_COMMIT_PATTERN = re.compile(r"(?<![0-9A-Za-z])[0-9a-f]{40}(?![0-9A-Za-z])")
INTEGRITY_ATTRIBUTE_PATTERN = re.compile(r'(?m)^(\s*integrity\s*=\s*")[^"]*(")')
INTEGRITY_PATTERN = re.compile(r"sha256-[A-Za-z0-9+/]{43}=")
COMMIT_PATTERN = re.compile(r"[0-9a-f]{40}")
ARCHIVE_URL_PATTERN = re.compile(r'"(?P<repo>https://github\.com/[^/]+/[^/]+)/archive/[0-9a-f]{40}\.tar\.gz"')


def validate_commit(commit: str) -> None:
    if COMMIT_PATTERN.fullmatch(commit) is None:
        raise ValueError("commit must be a full 40-character lowercase Git SHA")


def validate_integrity(integrity: str) -> None:
    if INTEGRITY_PATTERN.fullmatch(integrity) is None:
        raise ValueError("integrity must have the form sha256-<44-character base64 digest>")


def extract_spec_repo(content: str) -> str:
    """Return the upstream repository from the Open SOME/IP archive URL in MODULE.bazel."""
    matches = {match.group("repo") for match in ARCHIVE_URL_PATTERN.finditer(_find_archive_block(content).group(0))}
    if len(matches) != 1:
        raise ValueError(
            f"expected exactly one Open SOME/IP archive repository URL in MODULE.bazel; found {len(matches)}"
        )
    return matches.pop()


def _find_archive_block(content: str) -> re.Match[str]:
    matches = [
        match for match in ARCHIVE_BLOCK_PATTERN.finditer(content) if ARCHIVE_NAME_PATTERN.search(match.group(0))
    ]
    if len(matches) != 1:
        raise ValueError(f"expected exactly one Open SOME/IP archive pin in MODULE.bazel; found {len(matches)}")
    return matches[0]


def extract_module_commit(content: str) -> str:
    """Return the commit used by the archive URL and strip_prefix in MODULE.bazel."""
    commits = set(BLOCK_COMMIT_PATTERN.findall(_find_archive_block(content).group(0)))
    if len(commits) != 1:
        raise ValueError(f"expected one consistent commit in the Open SOME/IP archive pin; found {len(commits)}")
    return commits.pop()


def replace_module_pin(content: str, commit: str, integrity: str) -> str:
    """Update the archive commit (URL and strip_prefix) and integrity."""
    validate_commit(commit)
    validate_integrity(integrity)
    match = _find_archive_block(content)
    old_commit = extract_module_commit(content)
    block = match.group(0).replace(old_commit, commit)
    if len(INTEGRITY_ATTRIBUTE_PATTERN.findall(block)) != 1:
        raise ValueError("expected exactly one integrity attribute in the Open SOME/IP archive pin")
    block = INTEGRITY_ATTRIBUTE_PATTERN.sub(lambda found: f"{found.group(1)}{integrity}{found.group(2)}", block)
    return f"{content[: match.start()]}{block}{content[match.end() :]}"
