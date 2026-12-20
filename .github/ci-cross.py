#!/usr/bin/env python3
# Copyright (c) 2026 The Bitcoin Purity developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or https://opensource.org/license/mit/.

import argparse
import os
import shlex
import shutil
import subprocess
import sys
from pathlib import Path
from tempfile import TemporaryDirectory
from urllib.request import urlretrieve


def run(cmd, **kwargs):
    cmd = list(map(str, cmd))
    print("+ " + shlex.join(cmd), flush=True)
    return subprocess.run(cmd, check=True, **kwargs)


def prepare_tests():
    workspace = Path.cwd()
    build = workspace / "cross-build"
    build.mkdir()
    run(["tar", "-xf", "cross-binaries.tar", "-C", build])
    if sys.platform == "darwin":
        # The Linux depends linker disables ad-hoc signatures.
        for directory in ("bin", "src/secp256k1/bin", "src/univalue"):
            for executable in sorted((build / directory).glob("*")):
                run(["lipo", "-verify_arch", "arm64", executable])
                run(["codesign", "--force", "--sign", "-", executable])

    replacements = {
        "SRCDIR": workspace,
        "BUILDDIR": build,
        "RPCAUTH": workspace / "share/rpcauth/rpcauth.py",
    }
    lines = (build / "test/config.ini").read_text(encoding="utf8").splitlines()
    for index, line in enumerate(lines):
        key = line.partition("=")[0]
        if key in replacements:
            lines[index] = f"{key}={replacements[key]}"
    config = "\n".join(lines) + "\n"
    (workspace / "test/config.ini").write_text(config, encoding="utf8")
    (build / "test/config.ini").write_text(config, encoding="utf8")
    # test_runner.py starts child scripts from BUILDDIR even when invoked from SRCDIR.
    shutil.copytree(workspace / "test/functional", build / "test/functional")

    assets = build / "unit_test_data"
    assets.mkdir()
    urlretrieve("https://raw.githubusercontent.com/bitcoin-core/qa-assets/main/unit_test_data/script_assets_test.json",
                assets / "script_assets_test.json")


def run_unit_tests():
    build = Path.cwd() / "cross-build"
    suffix = ".exe" if os.name == "nt" else ""
    unit_env = {
        **os.environ,
        "DIR_UNIT_TEST_DATA": str(build / "unit_test_data"),
        "QT_QPA_PLATFORM": "windows" if os.name == "nt" else "cocoa",
        "QT_STYLE_OVERRIDE": "fusion",
        "QT_ASSUME_STDERR_HAS_CONSOLE": "1",
    }
    with TemporaryDirectory(prefix="cross-version-") as datadir:
        run([build / f"bin/bitcoind{suffix}", f"-datadir={datadir}", "-version"])
    run([build / f"bin/test_bitcoin-qt{suffix}"], env=unit_env)
    # Run all Boost suites in one process to catch global state left by earlier tests.
    run([build / f"bin/test_bitcoin{suffix}", "-l", "test_suite"], env=unit_env)
    with TemporaryDirectory(prefix="cross-chainstate-") as datadir:
        (Path(datadir) / "blocks").mkdir()
        result = run([build / f"bin/bitcoin-chainstate{suffix}", datadir],
                     stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, text=True)
        print(result.stdout, end="")
        # This executable can return zero even when chainstate initialization fails.
        if "Active Height: 0" not in [line.strip() for line in result.stdout.splitlines()]:
            raise RuntimeError("bitcoin-chainstate did not initialize the genesis chainstate")
    for test in (
        "src/secp256k1/bin/exhaustive_tests",
        "src/secp256k1/bin/noverify_tests",
        "src/secp256k1/bin/tests",
        "src/univalue/object",
        "src/univalue/unitester",
    ):
        run([build / f"{test}{suffix}"])


def run_functional_tests():
    timeout = f"--timeout-factor={os.environ['TEST_RUNNER_TIMEOUT_FACTOR']}"
    extra = shlex.split(os.environ.get("TEST_RUNNER_EXTRA", ""))
    if sys.platform == "darwin":
        run([sys.executable, "test/functional/feature_ipc_gui.py", "--gui-platform=cocoa", timeout])
        run([sys.executable, "test/functional/feature_ipc_lifecycle.py", timeout])
        extra.append("--previous-releases")
        if "--extended" in extra:
            extra.append("--exclude=feature_ipc_gui,feature_ipc_lifecycle")

    # Keep Windows wallet paths below MAX_PATH, including on self-hosted runners.
    tmp_root = Path(os.environ["RUNNER_TEMP"]).anchor if os.name == "nt" else None
    with TemporaryDirectory(prefix="_ _", dir=tmp_root) as tmpdir:
        run([sys.executable, "test/functional/test_runner.py",
             "--ci", "--quiet", "--jobs", str(os.cpu_count() or 1),
             f"--tmpdirprefix={tmpdir}", "--combinedlogslen=99999999", timeout, *extra])


def main():
    steps = {f.__name__: f for f in (prepare_tests, run_unit_tests, run_functional_tests)}
    parser = argparse.ArgumentParser(description="Test the cross-built CI artifacts on the target system.")
    parser.add_argument("step", choices=steps)
    steps[parser.parse_args().step]()


if __name__ == "__main__":
    main()
