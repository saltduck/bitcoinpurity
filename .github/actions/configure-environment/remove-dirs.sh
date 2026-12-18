#!/usr/bin/env bash
#
# Remove directories or files on a persistent runner. CI containers run as
# root, so files they wrote into bind-mounted directories (e.g. built depends
# packages, which sit in directories root created) may not be removable by the
# runner user. Fall back to sudo, and then to Docker, which the runner user can
# use to act as root anyway. Remove whatever is left after sudo in a single
# container, so that removing many paths doesn't start a container for each.

export LC_ALL=C

set -uo pipefail

left=()
for path in "$@"; do
  [ -e "$path" ] || continue
  echo "Removing $path ($(du -sh "$path" 2>/dev/null | cut -f1))"
  rm -rf -- "$path" 2>/dev/null && continue
  sudo -n rm -rf -- "$path" 2>/dev/null && continue
  left+=("$path")
done

[ "${#left[@]}" -eq 0 ] && exit 0

# Mount the parent of each path, since the path itself may be a file.
mounts=()
targets=()
for i in "${!left[@]}"; do
  mounts+=(--volume "$(dirname "${left[$i]}"):/parent/$i")
  targets+=("/parent/$i/$(basename "${left[$i]}")")
done
docker run --rm --network none "${mounts[@]}" mirror.gcr.io/ubuntu:24.04 \
  rm -rf -- "${targets[@]}"

for path in "${left[@]}"; do
  [ -e "$path" ] && echo "::warning title=Cleanup::Could not remove $path"
done
exit 0
