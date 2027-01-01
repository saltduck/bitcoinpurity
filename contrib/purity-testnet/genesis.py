#!/usr/bin/env python3
# Distributed under the MIT software license, see the accompanying
# file COPYING or https://opensource.org/license/mit/.
"""Print a new genesis object for a Purity testnet using the default target."""

import argparse
import hashlib
import json
import struct
import time


def hash256(data):
    return hashlib.sha256(hashlib.sha256(data).digest()).digest()


def genesis(timestamp, start):
    msg = timestamp.encode("utf-8")
    if not 1 <= len(msg) <= 90 or b"\0" in msg:
        raise ValueError("Expected 1 to 90 UTF-8 bytes without NUL")
    # Mirror CreateGenesisBlock: one 50 BTC OP_RETURN output, no witness.
    push = (b"\x4c" if len(msg) > 75 else b"") + bytes([len(msg)]) + msg
    script = bytes.fromhex("04ffff001d0104") + push
    tx = (struct.pack("<IB", 1, 1) + bytes(32) + struct.pack("<IB", 0xffffffff, len(script))
          + script + struct.pack("<IBQ", 0xffffffff, 1, 5_000_000_000) + b"\x01\x6a" + bytes(4))
    bits = 0x1e1fffff
    header = struct.pack("<I", 1) + bytes(32) + hash256(tx) + struct.pack("<II", start, bits)
    for nonce in range(2**32):
        block_hash = hash256(header + struct.pack("<I", nonce))[::-1]
        if int.from_bytes(block_hash, "big") <= 0x1fffff << 216:
            return dict(timestamp=timestamp, time=start, nonce=nonce, bits=f"{bits:08x}", hash=block_hash.hex())
    raise RuntimeError("Try another timestamp")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("timestamp", help="Unique coinbase text")
    parser.add_argument("--time", type=int, default=int(time.time()), help="Genesis Unix time")
    args = parser.parse_args()
    print(json.dumps(genesis(args.timestamp, args.time), indent=2))
