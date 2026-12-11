#!/usr/bin/env bash
# Copyright (c) 2026 The Bitcoin Purity developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or https://opensource.org/license/mit/.

set -euo pipefail

contents="$1/Contents"
arch=$2
for binary in MacOS/Bitcoin-Qt PlugIns/platforms/libqcocoa.dylib \
              PlugIns/multimedia/libdarwinmediaplugin.dylib PlugIns/tls/libqsecuretransportbackend.dylib; do
    lipo "$contents/$binary" -verify_arch "$arch"
done

# Include transitive frameworks and plugins that the startup test may never load.
find "$contents" -type f -print0 | while IFS= read -r -d '' binary; do
    kind=$(file -b "$binary")
    [[ "$kind" == *Mach-O* ]] || continue
    lipo "$binary" -verify_arch "$arch"
    otool -arch "$arch" -L "$binary" | awk '
        { print }
        /^[[:space:]]+\// && !/^[[:space:]]+\/(usr\/lib|System\/Library)\// {
            print "External absolute install name: " $0 > "/dev/stderr"
            failed = 1
        }
        END { exit failed }
    '
done
