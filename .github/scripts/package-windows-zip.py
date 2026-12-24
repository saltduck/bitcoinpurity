#!/usr/bin/env python3
# Copyright (c) 2026 The Bitcoin Purity developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or https://opensource.org/license/mit/.

"""Archive a staged Windows release with stable member order and metadata."""

import shutil
import sys
import time
import zipfile
from pathlib import Path


def main():
    package = Path(sys.argv[1])
    timestamp = time.gmtime(int(sys.argv[3]))[:6]
    with zipfile.ZipFile(sys.argv[2], "x") as archive:
        for path in sorted(package.rglob("*"), key=lambda item: item.as_posix()):
            if path.is_file():
                info = zipfile.ZipInfo(path.relative_to(package.parent).as_posix(), timestamp)
                info.create_system = 3
                info.external_attr = (0o100755 if path.suffix.lower() == ".exe" else 0o100644) << 16
                info.compress_type = zipfile.ZIP_DEFLATED
                with path.open("rb") as source, archive.open(info, "w") as target:
                    shutil.copyfileobj(source, target)


if __name__ == "__main__":
    main()
