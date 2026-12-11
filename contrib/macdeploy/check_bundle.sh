#!/usr/bin/env bash
# Copyright (c) 2026 The Bitcoin Purity developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or https://opensource.org/license/mit/.

export LC_ALL=C
set -euo pipefail

contents=$(realpath "$1/Contents")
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
    otool -arch "$arch" -L "$binary" | while IFS= read -r line; do
        printf '%s\n' "$line"
        [[ "$line" == [[:space:]]* ]] || continue
        name=${line#"${line%%[![:space:]]*}"}
        name=${name%%" (compatibility version "*}
        case "$name" in
            @executable_path/*) target="$contents/MacOS/${name#*/}" ;;
            @loader_path/*) target="${binary%/*}/${name#*/}" ;;
            /usr/lib/*|/System/Library/*) continue ;;
            /*) echo "External absolute install name in $binary: $name" >&2; exit 1 ;;
            *) continue ;;
        esac
        if [[ ! -f "$target" ]] || ! resolved=$(realpath "$target") || [[ "$resolved" != "$contents/"* ]]; then
            echo "Missing or external bundle dependency in $binary: $name" >&2
            exit 1
        fi
    done
done
