#!/usr/bin/env python3
# Distributed under the MIT software license, see the accompanying
# file COPYING or https://opensource.org/license/mit/.
"""Exercise the launcher with a temporary Git origin and small real CMake builds."""

import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest


CMAKE = """\
cmake_minimum_required(VERSION 3.16)
project(launcher_fixture LANGUAGES C)
execute_process(COMMAND git symbolic-ref --short HEAD WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
                OUTPUT_VARIABLE branch OUTPUT_STRIP_TRAILING_WHITESPACE)
file(READ revision.txt revision)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
foreach(target bitcoind bitcoin-cli)
    add_executable(${target} program.c)
    target_compile_definitions(${target} PRIVATE BUILD="${branch}/${revision}/${target}")
endforeach()
"""

PROGRAM = """\
#include <stdio.h>
int main(int argc, char **argv) {
    puts(BUILD);
    for (int i = 1; i < argc; ++i) puts(argv[i]);
    return 0;
}
"""


class LauncherTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name).resolve()
        self.env = dict(os.environ, XDG_CACHE_HOME=str(self.root / "cache"))
        self.repo = self.root / "origin with spaces"
        self.repo.mkdir()
        self.git("init", "-q", "-b", "labs/fast")
        (self.repo / "CMakeLists.txt").write_text(CMAKE)
        (self.repo / "program.c").write_text(PROGRAM)
        self.commit("one")
        self.git("branch", "work")
        # The launcher lives in an independent checkout with unrelated edits.
        checkout = self.root / "checkout"
        subprocess.run(["git", "clone", "-q", str(self.repo), checkout], check=True)
        self.launcher = checkout / "contrib/purity-testnet/run.py"
        self.launcher.parent.mkdir(parents=True)
        shutil.copyfile(Path(__file__).with_name("run.py"), self.launcher)
        self.params = self.launcher.with_name("testnets.json")
        self.params.write_text(json.dumps({"schema_version": 1, "networks": {
            "alpha": {"branch": "labs/fast"}, "beta": {"branch": "work"},
            "unknown": {"branch": "missing"}, "invalid": {"branch": "../work"},
        }}))
        self.local = checkout / "revision.txt"
        self.local.write_text("uncommitted")

    def git(self, *args):
        subprocess.run(["git", "-c", "user.name=Fixture", "-c", "user.email=test@example.invalid",
                        "-c", "commit.gpgsign=false", *args], cwd=self.repo, check=True)

    def commit(self, revision):
        (self.repo / "revision.txt").write_text(revision)
        self.git("add", ".")
        self.git("commit", "-qm", revision)

    def launch(self, *args, success=True):
        result = subprocess.run([sys.executable, self.launcher, *args], cwd=self.root,
                                env=self.env, capture_output=True, text=True)
        if success:
            self.assertEqual(result.returncode, 0, result.stderr)
        else:
            self.assertNotEqual(result.returncode, 0)
        self.assertEqual(self.local.read_text(), "uncommitted")
        return result

    def test_fetch_cache_update_and_failure(self):
        first = self.launch("alpha", "node", "-datadir=path with spaces")
        self.assertEqual(first.stdout.splitlines(), ["labs/fast/one/bitcoind", "-chain=alpha",
                         f"-testnetparams={self.params}", "-datadir=path with spaces"])
        self.assertIn("work/one/bitcoind", self.launch("beta", "node").stdout)
        # A repeated launch must not configure or rebuild.
        self.env["CMAKE_GENERATOR"] = "intentionally unavailable"
        self.assertEqual(first.stdout, self.launch("alpha", "node", "-datadir=path with spaces").stdout)
        self.env = dict(os.environ, XDG_CACHE_HOME=str(self.root / "cache"))
        self.commit("two")
        self.assertIn("labs/fast/one/bitcoin-cli", self.launch("alpha", "cli", "stop").stdout)
        self.assertIn("labs/fast/two/bitcoind", self.launch("alpha", "node").stdout)
        (self.repo / "CMakeLists.txt").write_text('message(FATAL_ERROR "broken fixture")')
        self.commit("bad")
        self.assertIn("broken fixture", self.launch("alpha", "node", success=False).stderr)
        self.assertIn("labs/fast/two/bitcoin-cli", self.launch("alpha", "cli", "stop").stdout)
        self.assertIn("labs/fast/two/bitcoind", self.launch("--offline", "alpha", "node").stdout)
        self.assertIn("work/one/bitcoind", self.launch("--offline", "beta", "node").stdout)

    def test_explicit_repo_and_manual_build(self):
        self.launch("--repo", str(self.repo), "alpha", "node")
        marker, = (self.root / "cache").rglob("alpha.current")
        bindir = marker.parent / marker.read_text()
        mapping = self.root / "builds.json"
        mapping.write_text(json.dumps({"labs/fast": str(bindir)}))
        self.assertIn("labs/fast/one/bitcoin-cli", self.launch("--builds", str(mapping), "alpha", "cli").stdout)
        self.repo.rename(self.root / "disconnected")
        self.launch("alpha", "node", success=False)
        self.assertIn("labs/fast/one/bitcoin-cli", self.launch("alpha", "cli", "stop").stdout)
        self.assertIn("labs/fast/one/bitcoind", self.launch("--offline", "alpha", "node").stdout)

    def test_ref_and_argument_validation(self):
        self.git("tag", "missing")
        for args in (("unknown", "node"), ("invalid", "node"), ("alpha", "node", "--chain=main"),
                     ("--offline", "alpha", "node"), ("alpha", "cli", "-testnetparams=other")):
            with self.subTest(args=args):
                self.launch(*args, success=False)
        self.assertFalse(list((self.root / "cache").rglob("*.current")))


if __name__ == "__main__":
    unittest.main()
