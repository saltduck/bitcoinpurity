#!/usr/bin/env sh
# Distributed under the MIT software license, see the accompanying file COPYING.
export LC_ALL=C
set -eu

# pkgconf 1.4 treats the version probe from CMake as a module query.
if [ "$#" -eq 2 ] && [ "$1" = --static ] && [ "$2" = --version ]; then
  exec /usr/bin/pkg-config --version
fi

exec /usr/bin/pkg-config "$@"
