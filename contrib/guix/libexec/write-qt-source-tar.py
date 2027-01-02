#!/usr/bin/env python3
"""Write the verified Depends downloads with fixed USTAR member metadata."""

import os
from pathlib import Path
import sys
import tarfile


def main():
    output, epoch, *names = sys.argv[1:]
    with tarfile.open(output, "w", format=tarfile.USTAR_FORMAT) as archive:
        for name in sorted(names):
            with Path(name).open("rb") as source:
                member = tarfile.TarInfo(name)
                member.size = os.fstat(source.fileno()).st_size
                member.mode = 0o644
                member.mtime = int(epoch)
                archive.addfile(member, source)


if __name__ == "__main__":
    main()
