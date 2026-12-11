#!/usr/bin/env bash
#
# Copyright (c) 2026 The Bitcoin Purity developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.

export LC_ALL=C
set -euo pipefail

qt_prefix=$1
source_archive=${2:-}
qt_build_root=$(mktemp -d "${RUNNER_TEMP:-${TMPDIR:-/tmp}}/purity-qt.XXXXXXXX")
qt_tag=v6.8.4-lts-lgpl

fetch_module() {
    local module=$1 commit=$2 source_dir="$qt_build_root/$1"
    git clone --depth 1 --branch "$qt_tag" "https://github.com/qt/$module.git" "$source_dir"
    if [[ $(git -C "$source_dir" rev-parse HEAD) != "$commit" ]]; then
        echo "Unexpected revision for $module at $qt_tag" >&2
        exit 1
    fi
    if [[ -n "$source_archive" ]]; then
        git -C "$source_dir" archive --prefix="$module/" "$commit" | gzip -n > "$qt_build_root/$module.tar.gz"
    fi
}

fetch_module qtbase ed77a3ca9ef1bf5e33b6f32ea41110734fb14e88
fetch_module qttools fd835497a2c0d441ea08a35b09b6abd2b5c29b48
fetch_module qttranslations ba2badad1dcb34f0755bc79a27da0485991c5a77
fetch_module qtshadertools db082dc438b2d35835679fa820c93290e9160867
fetch_module qtmultimedia 5915e45750f13fe3bfe1b98c57523dba3385d56c

if [[ -n "$source_archive" ]]; then
    writer="$PWD/contrib/guix/libexec/write-qt-source-tar.py"
    epoch=$(git log -1 --format=%at)
    (cd "$qt_build_root" && python3 "$writer" "$source_archive" "$epoch" ./*.tar.gz)
fi

build_module() (
    local module=$1
    shift
    mkdir -p "$qt_build_root/build-$module"
    cd "$qt_build_root/build-$module"
    "$@" -- -DCMAKE_OSX_DEPLOYMENT_TARGET=13.0
    cmake --build . --parallel 4
    cmake --install .
)

git -C "$qt_build_root/qtbase" apply -p2 "$PWD/depends/patches/qt/fix-macos26-qyield.patch"
git -C "$qt_build_root/qtbase" apply "$PWD/depends/vcpkg-ports/purity-qt6/qt5-compatible-ini.diff"
build_module qtbase "$qt_build_root/qtbase/configure" \
    -prefix "$qt_prefix" -release -opensource -confirm-license \
    -nomake examples -nomake tests -no-dbus -no-openssl -no-feature-brotli -securetransport
build_module qttools "$qt_prefix/bin/qt-configure-module" "$qt_build_root/qttools" \
    -no-feature-assistant -no-feature-designer -no-feature-qdoc
build_module qttranslations "$qt_prefix/bin/qt-configure-module" "$qt_build_root/qttranslations"
build_module qtshadertools "$qt_prefix/bin/qt-configure-module" "$qt_build_root/qtshadertools"
build_module qtmultimedia "$qt_prefix/bin/qt-configure-module" "$qt_build_root/qtmultimedia" \
    -no-feature-ffmpeg

test -f "$qt_prefix/plugins/tls/libqsecuretransportbackend.dylib"
test -f "$qt_prefix/plugins/multimedia/libdarwinmediaplugin.dylib"
