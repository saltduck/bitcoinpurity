#!/bin/sh
# Copyright (c) 2026 The Bitcoin Purity developers
# Distributed under the MIT software license.
export LC_ALL=C
set -eu
if [ "$#" -ne 3 ]; then
    echo "Usage: sh $0 ABSOLUTE_WORK_DIR ABSOLUTE_PREFIX JOBS" >&2
    exit 1
fi
ipc_root=$(cd "$(dirname "$0")/../.." && pwd)
ipc_work=$1
ipc_prefix=$2
ipc_jobs=$3
capnp_version=$(awk -F= '/_version=/ {print $2; exit}' "$ipc_root/depends/packages/native_capnp.mk")
capnp_sha=$(awk -F= '/_sha256_hash=/ {print $2; exit}' "$ipc_root/depends/packages/native_capnp.mk")
mp_version=$(awk -F= '/_version=/ {print $2; exit}' "$ipc_root/depends/packages/native_libmultiprocess.mk")
mp_sha=$(awk -F= '/_sha256_hash=/ {print $2; exit}' "$ipc_root/depends/packages/native_libmultiprocess.mk")
mp_source="bitcoin-$mp_version/src/ipc/libmultiprocess"
mkdir -p "$ipc_work" "$ipc_prefix"
cd "$ipc_work"
# The archive, source and build directory names carry the version, so a work
# directory left by an earlier Cap'n Proto version can be reused.
capnp_source="capnproto-c++-$capnp_version"
if [ ! -f "$capnp_source.tar.gz" ]; then
    curl -fL --retry 3 "https://capnproto.org/$capnp_source.tar.gz" -o "$capnp_source.tar.gz"
fi
if [ ! -f "multiprocess-$mp_version.tar.gz" ]; then
    curl -fL --retry 3 "https://codeload.github.com/bitcoin/bitcoin/tar.gz/$mp_version" -o "multiprocess-$mp_version.tar.gz"
fi
printf '%s  %s\n' "$capnp_sha" "$capnp_source.tar.gz" "$mp_sha" "multiprocess-$mp_version.tar.gz" | shasum -a 256 -c -
# Extract with the current time (-m) rather than the release dates of the
# archives. On macOS the work directory is often under TMPDIR, where dirhelper
# removes files older than three days every day at 03:35, and cmake --install
# gives the installed headers the times of their sources, so the prefix would
# lose headers while later builds still include them.
# The marker file keeps a tree whose extraction was interrupted from being reused.
if [ ! -f "$capnp_source/.ipc-deps-extracted" ]; then
    rm -rf "$capnp_source"
    tar xmf "$capnp_source.tar.gz"
    touch "$capnp_source/.ipc-deps-extracted"
fi
if [ ! -d "$mp_source" ]; then tar xmf "multiprocess-$mp_version.tar.gz"; fi
cmake -S "$capnp_source" -B "capnp-build-$capnp_version" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$ipc_prefix" \
    -DBUILD_TESTING=OFF -DWITH_OPENSSL=OFF -DWITH_ZLIB=OFF
cmake --build "capnp-build-$capnp_version" -j "$ipc_jobs"
cmake --install "capnp-build-$capnp_version"
cmake -S "$mp_source" -B "mp-build-$mp_version" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$ipc_prefix" \
    -DCMAKE_PREFIX_PATH="$ipc_prefix"
cmake --build "mp-build-$mp_version" -j "$ipc_jobs"
cmake --install "mp-build-$mp_version"
