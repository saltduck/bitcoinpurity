#!/usr/bin/env python3
#
# Copyright (c) 2026 The Bitcoin Purity developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.

"""
Check the GitHub Actions workflows and composite actions in .github:
a.) an action of another repository is referenced by a full commit hash,
    followed by a comment that names the version, and
b.) a workflow sets its top-level permissions, without write access. A job
    that needs more asks for it itself.
"""

import glob
import re
import sys

USES = re.compile(r"^\s*(?:-\s+)?uses:\s*(\S+)(.*)$")
PINNED = re.compile(r"^[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+(?:/[A-Za-z0-9_.-]+)*@[0-9a-f]{40}$")
VERSION_COMMENT = re.compile(r"^\s+#\s*v\d\S*")
TOP_LEVEL_KEY = re.compile(r"^[A-Za-z_'\"-][^#]*:")
PERMISSION = re.compile(r"^\s+[a-z-]+:\s*(\S+)")


def check_uses(path, lines):
    errors = []
    for number, line in enumerate(lines, start=1):
        match = USES.match(line)
        if not match:
            continue
        reference, rest = match.groups()
        reference = reference.strip("'\"")
        if reference.startswith("./"):
            continue
        if not PINNED.match(reference):
            errors.append(f"{path}:{number}: '{reference}' is not referenced by a full commit hash")
        elif not VERSION_COMMENT.match(rest):
            errors.append(f"{path}:{number}: '{reference}' has no comment that names the version")
    return errors


def check_permissions(path, lines):
    start = next((i for i, line in enumerate(lines) if line.startswith("permissions:")), None)
    if start is None:
        return [f"{path}: the workflow does not set top-level permissions"]
    value = lines[start][len("permissions:"):].split("#")[0].strip()
    if value:
        if value not in ("{}", "read-all"):
            return [f"{path}:{start + 1}: top-level permissions '{value}' grant write access"]
        return []
    errors = []
    for offset, line in enumerate(lines[start + 1:], start=start + 2):
        if TOP_LEVEL_KEY.match(line):
            break
        match = PERMISSION.match(line.split("#")[0])
        if match and match.group(1) not in ("read", "none"):
            errors.append(f"{path}:{offset}: top-level permissions grant '{match.group(1)}'; set it on the job that needs it")
    return errors


def main():
    workflows = sorted(glob.glob(".github/workflows/*.yml") + glob.glob(".github/workflows/*.yaml"))
    actions = sorted(glob.glob(".github/actions/*/action.yml") + glob.glob(".github/actions/*/action.yaml"))
    errors = []
    for path in workflows + actions:
        with open(path, encoding="utf8") as file:
            lines = file.read().splitlines()
        errors += check_uses(path, lines)
        if path in workflows:
            errors += check_permissions(path, lines)
    for error in errors:
        print(error)
    if errors:
        print(f"\n{len(errors)} problem(s) in the GitHub Actions configuration")
        sys.exit(1)


if __name__ == "__main__":
    main()
