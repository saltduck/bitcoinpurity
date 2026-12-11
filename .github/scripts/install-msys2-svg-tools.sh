#!/usr/bin/env bash
# Distributed under the MIT software license, see the accompanying file COPYING.
export LC_ALL=C
set -eu

export PATH="/mingw64/bin:/usr/bin:$PATH"

if rsvg-convert --version && magick -version; then
  exit 0
fi

for attempt in 1 2 3; do
  if pacman -Sy --needed --noconfirm mingw-w64-x86_64-librsvg mingw-w64-x86_64-imagemagick; then
    rsvg-convert --version
    magick -version
    exit 0
  fi
  if [[ $attempt -lt 3 ]]; then sleep 10; fi
done
exit 1
