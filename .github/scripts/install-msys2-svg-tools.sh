#!/usr/bin/env bash
# Distributed under the MIT software license, see the accompanying file COPYING.
export LC_ALL=C
set -eu

export PATH="/ucrt64/bin:/usr/bin:$PATH"

if /ucrt64/bin/rsvg-convert.exe --version && /ucrt64/bin/magick.exe -version; then
  exit 0
fi

for attempt in 1 2 3; do
  if pacman -Sy --needed --noconfirm mingw-w64-ucrt-x86_64-librsvg mingw-w64-ucrt-x86_64-imagemagick; then
    /ucrt64/bin/rsvg-convert.exe --version
    /ucrt64/bin/magick.exe -version
    exit 0
  fi
  if [[ $attempt -lt 3 ]]; then sleep 10; fi
done
exit 1
