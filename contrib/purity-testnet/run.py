#!/usr/bin/env python3
# Distributed under the MIT software license, see the accompanying
# file COPYING or https://opensource.org/license/mit/.
"""Fetch, build and run the Git branch selected by a named Purity testnet."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile


PROGRAMS = {"node": "bitcoind", "cli": "bitcoin-cli"}
SUFFIX = ".exe" if os.name == "nt" else ""


def unique_object(pairs):
    result = {}
    for key, value in pairs:
        if key in result:
            raise ValueError(f"Duplicate key: {key}")
        result[key] = value
    return result


def read_json(path):
    return json.loads(path.read_text(encoding="utf-8"), object_pairs_hook=unique_object)


def git(*args, cwd=None):
    return subprocess.check_output(["git", *args], cwd=cwd, encoding="utf-8").strip()


def repository(source):
    # The shared network description can select a branch, never a repository.
    if source is None:
        source = git("remote", "get-url", "origin", cwd=Path(__file__).resolve().parent)
        if not re.match(r"^[\w+.-]+://|^[^/]+:", source) and not Path(source).is_absolute():
            source = str(Path(__file__).resolve().parents[2] / source)
    if not source or source.startswith("-") or "::" in source.split("/", 1)[0]:
        raise ValueError("Invalid Git repository")
    if Path(source).is_dir():
        return str(Path(source).resolve())
    return source


def cache_key(*parts):
    return hashlib.sha256(json.dumps(parts).encode()).hexdigest()


def complete(directory):
    files = [directory / (exe + SUFFIX) for exe in PROGRAMS.values()]
    return all(path.is_file() and os.access(path, os.X_OK) for path in files)


def build(repo, branch, commit, destination, options):
    # Never check out code in the user's working tree. Publish the complete
    # pair only after both executables have been built from the expected ref.
    with tempfile.TemporaryDirectory(dir=destination.parent, prefix="build-") as tmp:
        source = Path(tmp) / "src"
        out = Path(tmp) / "build"
        subprocess.run(["git", "clone", "--no-local", "--single-branch", "--no-tags",
                        "--depth=1", "--branch", branch, "--", repo, source],
                       check=True, stdout=sys.stderr)
        if (git("symbolic-ref", "HEAD", cwd=source) != f"refs/heads/{branch}" or
                git("rev-parse", "HEAD", cwd=source) != commit):
            raise ValueError("Remote branch changed during checkout. Retry the launch.")
        subprocess.run(["cmake", "-S", source, "-B", out, "-DBUILD_TESTS=OFF",
                        "-DCMAKE_BUILD_TYPE=Release", *options], check=True, stdout=sys.stderr)
        subprocess.run(["cmake", "--build", out, "--config", "Release", "--parallel",
                        os.environ.get("CMAKE_BUILD_PARALLEL_LEVEL") or str(min(4, os.cpu_count() or 1)),
                        "--target", *PROGRAMS.values()], check=True, stdout=sys.stderr)
        bindir = out / "bin"
        if not complete(bindir):
            bindir /= "Release"
        if not complete(bindir):
            raise ValueError("CMake did not produce both bitcoind and bitcoin-cli")
        try:
            if destination.exists() and not complete(destination):
                # Move a partial cache entry aside only after its replacement is ready.
                destination.rename(Path(tmp) / "incomplete")
            bindir.rename(destination)
        except OSError:
            # A concurrent launch may have published the same revision first.
            if not complete(destination):
                raise


def automatic_build(args, branch):
    repo = repository(args.repo)
    cache = Path(os.environ.get("XDG_CACHE_HOME") or Path.home() / ".cache")
    root = cache.resolve() / "bitcoinpurity" / "testnets" / cache_key(repo, branch)
    root.mkdir(parents=True, exist_ok=True, mode=0o700)
    current = root / (args.network + ".current")
    # Keep CLI commands (especially stop) on the selected build without
    # contacting the remote or switching revisions while the node is running.
    if args.offline or (args.program == "cli" and current.exists()):
        if current.exists():
            key = current.read_text(encoding="ascii").strip()
            if re.fullmatch("[0-9a-f]{64}", key) and complete(root / key):
                return root / key
        raise ValueError("No complete cached build for this testnet. Start the node online first.")

    ref = f"refs/heads/{branch}"
    git("check-ref-format", ref)
    try:
        remote = git("ls-remote", "--exit-code", "--refs", "--", repo, ref)
    except subprocess.CalledProcessError as error:
        if error.returncode == 2:
            raise ValueError(f"Branch {branch!r} was not found in the selected repository") from error
        raise
    commit, _, fetched_ref = remote.partition("\t")
    if fetched_ref != ref or not re.fullmatch("[0-9a-f]{40}|[0-9a-f]{64}", commit):
        raise ValueError(f"Unexpected remote ref for branch {branch}")
    key = cache_key(commit, args.cmake_arg)
    destination = root / key
    print(f"Testnet {args.network} using {branch} at {commit}", file=sys.stderr)
    if not complete(destination):
        build(repo, branch, commit, destination, args.cmake_arg)
    with tempfile.NamedTemporaryFile(dir=root, mode="w", delete=False) as marker:
        marker.write(key)
    os.replace(marker.name, current)
    return destination


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--params", type=Path, default=Path(__file__).with_name("testnets.json"))
    location = parser.add_mutually_exclusive_group()
    location.add_argument("--repo", help="Trusted Git URL or path (default: this checkout's origin)")
    location.add_argument("--builds", type=Path, help="Use a local branch-to-bin mapping instead of Git and CMake")
    parser.add_argument("--offline", action="store_true", help="Reuse this network's last build without fetching")
    parser.add_argument("--cmake-arg", action="append", default=[], help="Extra CMake definition, e.g. --cmake-arg=-DBUILD_GUI=OFF")
    parser.add_argument("network")
    parser.add_argument("program", choices=PROGRAMS)
    parser.add_argument("args", nargs=argparse.REMAINDER)
    args = parser.parse_args()
    try:
        reserved = {"main", "mainnet", "test", "testnet", "testnet3", "testnet4", "signet", "regtest"}
        if args.network in reserved or not re.fullmatch("[a-z][a-z0-9_-]{0,47}", args.network):
            parser.error("Invalid or reserved network name")
        params = args.params.resolve(strict=True)
        config = read_json(params)
        if config.get("schema_version") != 1:
            parser.error("Expected testnet schema version 1")
        if args.network not in config["networks"]:
            parser.error(f"Unknown testnet {args.network} in {params}")
        profile = config["networks"][args.network]
        branch = profile.get("branch")
        if not isinstance(branch, str) or not re.fullmatch(r"[A-Za-z0-9_+][A-Za-z0-9_./+-]*", branch):
            parser.error(f"Set a valid branch for {args.network} or run the binary directly")
        for arg in args.args:
            if not arg.startswith("-"):
                break
            option = arg.lstrip("-").split("=", 1)[0].removeprefix("no")
            if option in {"chain", "testnetparams", "testnet", "testnet4", "regtest", "signet"}:
                parser.error(f"Cannot override network selection with {arg}")
        if args.cmake_arg and (args.offline or args.builds or any(not arg.startswith("-D") for arg in args.cmake_arg)):
            parser.error("CMake definitions require an online automatic build and must start with -D")
        if args.builds:
            builds = read_json(args.builds)
            if branch not in builds:
                parser.error(f"No local build registered for branch {branch}")
            bindir = Path(builds[branch])
            if not bindir.is_absolute():
                parser.error("Build directories must be absolute")
        else:
            bindir = automatic_build(args, branch)
        binary = bindir / (PROGRAMS[args.program] + SUFFIX)
        os.execv(binary, [str(binary), f"-chain={args.network}", f"-testnetparams={params}", *args.args])
    except subprocess.CalledProcessError as error:
        parser.error(f"{error.cmd[0]} {error.cmd[1]} failed (exit {error.returncode})")
    except (OSError, ValueError, KeyError, TypeError, AttributeError) as error:
        parser.error(str(error))


if __name__ == "__main__":
    main()
