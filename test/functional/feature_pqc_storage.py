#!/usr/bin/env python3
# Copyright (c) 2026 The Bitcoin Purity developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test the post-quantum witness storage mode.

The mode is specified in doc/purity-pqc-witness-storage.md. The comments name
the entries of that document's test plan. Node 0 uses the mode, node 1 keeps
complete blocks and serves as the archive, node 2 is used without validation
records and to build a competing chain.
"""

from collections import namedtuple
import copy
import os
import socket
import struct
import sys

from test_framework.address import ADDRESS_BCRT1_UNSPENDABLE
from test_framework.blocktools import add_witness_commitment, create_block, create_coinbase
from test_framework.crypto import mldsa
from test_framework.key import ECKey
from test_framework.messages import (
    CBlock,
    CBlockHeader,
    CBlockLocator,
    CInv,
    COIN,
    COutPoint,
    CTransaction,
    CTxIn,
    CTxInWitness,
    CTxOut,
    MSG_BLOCK,
    MSG_WITNESS_FLAG,
    from_hex,
    msg_getblocks,
    msg_getdata,
    ser_compact_size,
    sha256,
)
from test_framework.p2p import P2PInterface
from test_framework.script import (
    CScript,
    OP_0,
    OP_1ADD,
    OP_CHECKSIG,
    OP_CHECKSIGVERIFY,
    OP_DROP,
    OP_DUP,
    OP_ELSE,
    OP_ENDIF,
    OP_EQUALVERIFY,
    OP_FROMALTSTACK,
    OP_HASH160,
    OP_IF,
    OP_NUMEQUAL,
    OP_TOALTSTACK,
    OP_TRUE,
    SIGHASH_ALL,
    SegwitV0SignatureHash,
    hash160,
)
from test_framework.script_util import script_to_p2wsh_script
from test_framework.test_framework import BitcoinTestFramework
from test_framework.test_node import ErrorMatch
from test_framework.util import assert_equal, assert_raises_rpc_error

PURITY_HEIGHT = 200
PQC_HEIGHT = 250
SHARED_HEIGHT = 260
KEEP = 291
FEE = 20_000
TAG = b"P2WSH/ML-DSA-65/group/v1"
BODY_SIZE = {"signature": mldsa.SIGNATURE_SIZE, "pubkey": mldsa.PUBKEY_SIZE}
PAIR = mldsa.SIGNATURE_SIZE + mldsa.PUBKEY_SIZE  # 5261 bytes moved per pair
ERR_DELETED = "Block not available (post-quantum witness data deleted)"

PQKey = namedtuple("PQKey", "pk sk")
Coin = namedtuple("Coin", "outpoint value script script_pubkey")
Stored = namedtuple("Stored", "hash height raw txids wtxids pairs")


def single_script(pq_pk):
    return CScript([sha256(pq_pk), OP_CHECKSIG])


def dual_script(ec_pubkey, pq_pk):
    return CScript([OP_IF, OP_DUP, OP_HASH160, hash160(ec_pubkey), OP_EQUALVERIFY, OP_CHECKSIG,
                    OP_ELSE, sha256(pq_pk), OP_CHECKSIG, OP_ENDIF])


def multisig_script(pq_pks, m):
    ops = [OP_0, OP_TOALTSTACK]
    for pk in pq_pks:
        ops += [OP_IF, sha256(pk), OP_CHECKSIGVERIFY, OP_FROMALTSTACK, OP_1ADD, OP_TOALTSTACK, OP_ENDIF]
    return CScript(ops + [OP_FROMALTSTACK, m, OP_NUMEQUAL])


class PQCStorageTest(BitcoinTestFramework):
    def set_test_params(self):
        self.num_nodes = 3
        self.setup_clean_chain = True
        self.base_args = [
            f"-testactivationheight=purity@{PURITY_HEIGHT}",
            f"-testactivationheight=rdtsgrandfatherfix@{PURITY_HEIGHT}",
            f"-testactivationheight=pqc@{PQC_HEIGHT}",
            f"-testactivationheight=pqcshared@{SHARED_HEIGHT}",
            "-corepolicy=0",
            "-blockprioritysize=0",
            # Block files of 64 KiB, so that a few hundred blocks fill several.
            "-fastprune",
            f"-pqwitnesskeep={KEEP}",
        ]
        self.extra_args = [self.base_args + ["-pqwitnessstorage=split"], self.base_args, self.base_args]

    def restart(self, index, mode, extra=()):
        self.restart_node(index, extra_args=self.base_args + [f"-pqwitnessstorage={mode}", *extra])

    # Building blocks

    def make_block(self, txs=()):
        node = self.nodes[0]
        tip = node.getbestblockhash()
        block = create_block(int(tip, 16), create_coinbase(node.getblockcount() + 1),
                             node.getblockheader(tip)["time"] + 1)
        block.vtx.extend(txs)
        add_witness_commitment(block)
        block.solve()
        return block

    def accept_block(self, txs=()):
        node = self.nodes[0]
        block = self.make_block(txs)
        assert_equal(node.submitblock(block.serialize().hex()), None)
        assert_equal(node.getbestblockhash(), block.hash)
        return block

    def mine_to(self, height):
        while self.nodes[0].getblockcount() < height:
            self.accept_block()

    def mine(self, count):
        if count > 0:
            self.generatetoaddress(self.nodes[0], count, ADDRESS_BCRT1_UNSPENDABLE)

    def fund(self, scripts):
        node = self.nodes[0]
        coinbase = node.getblock(node.getblockhash(self.next_coinbase), 2)["tx"][0]
        self.next_coinbase += 1
        value = (50 * COIN - FEE) // len(scripts)
        tx = CTransaction()
        tx.vin = [CTxIn(COutPoint(int(coinbase["txid"], 16), 0))]
        tx.vout = [CTxOut(value, script_to_p2wsh_script(script)) for script in scripts]
        self.accept_block([tx])
        txid = int(tx.rehash(), 16)
        return [Coin(COutPoint(txid, i), value, script, script_to_p2wsh_script(script)) for i, script in enumerate(scripts)]

    def spend(self, coins):
        self.output_count += 1
        tx = CTransaction()
        tx.vin = [CTxIn(coin.outpoint) for coin in coins]
        tx.vout = [CTxOut(sum(coin.value for coin in coins) - FEE, script_to_p2wsh_script(CScript([self.output_count, OP_DROP, OP_TRUE])))]
        tx.wit.vtxinwit = [CTxInWitness() for _ in coins]
        return tx

    def pq_sig(self, tx, index, coin, key, context=b""):
        sighash = SegwitV0SignatureHash(coin.script, tx, index, SIGHASH_ALL, coin.value)
        return mldsa.sign(key.sk, sighash, context) + bytes([SIGHASH_ALL])

    def spend_single(self, coin, key, extra=()):
        tx = self.spend([coin])
        tx.wit.vtxinwit[0].scriptWitness.stack = [self.pq_sig(tx, 0, coin, key), key.pk, *extra, coin.script]
        tx.rehash()
        return tx

    def spend_shared(self, coins, keys):
        """The first input of each script carries signature and key, the others the script."""
        tx = self.spend(coins)
        outputs_hash = sha256(ser_compact_size(len(coins)) + b"".join(CTxOut(coin.value, coin.script_pubkey).serialize() for coin in coins))
        seen = set()
        for i, (coin, key) in enumerate(zip(coins, keys)):
            if coin.script in seen:
                tx.wit.vtxinwit[i].scriptWitness.stack = [coin.script]
            else:
                seen.add(coin.script)
                tx.wit.vtxinwit[i].scriptWitness.stack = [self.pq_sig(tx, i, coin, key, TAG + outputs_hash + struct.pack("<I", i)), key.pk, coin.script]
        tx.rehash()
        return tx

    def spend_multisig(self, coin, keys, signers):
        tx = self.spend([coin])
        stack = []
        for i in reversed(range(len(keys))):
            stack += [self.pq_sig(tx, 0, coin, keys[i]), keys[i].pk, b"\x01"] if i in signers else [b""]
        tx.wit.vtxinwit[0].scriptWitness.stack = stack + [coin.script]
        tx.rehash()
        return tx

    def remember(self, block_hash, pairs):
        """A block as it is before any conversion."""
        node = self.nodes[0]
        block = node.getblock(block_hash, 2)
        return Stored(block_hash, block["height"], node.getblock(block_hash, 0), [tx["txid"] for tx in block["tx"]],
                      [tx["hash"] for tx in block["tx"]], pairs)

    def store(self, txs, pairs):
        block = self.accept_block(txs)
        stored = self.remember(block.hash, pairs)
        assert_equal(stored.raw, block.serialize().hex())
        return stored

    # Looking at the storage

    def pq_dir(self, index=0):
        return self.nodes[index].blocks_path / "pqv1"

    def pq_files(self, index=0):
        return sorted(name for name in os.listdir(self.pq_dir(index)) if name.endswith(".dat")) if self.pq_dir(index).exists() else []

    def info(self, index=0):
        return self.nodes[index].getpqstorageinfo()

    def file_of(self, block_hash):
        """The block file of a block that is still in its original file."""
        return self.nodes[0].getblocklocations(block_hash, 1)[0]["file"]

    def with_pairs(self):
        return [stored for stored in self.blocks.values() if stored.pairs]

    def assert_complete(self, index=0):
        """Every remembered block reads back byte for byte."""
        for stored in self.blocks.values():
            assert_equal(self.nodes[index].getblock(stored.hash, 0), stored.raw)

    def assert_views(self, state, names=None):
        for name, stored in self.blocks.items():
            if names is not None and name not in names:
                continue
            view = self.nodes[0].getpqblockview(stored.hash)
            if stored.pairs == 0:
                # Without a recognized script the block is complete, in the original or in a copied file.
                assert_equal((name, view["state"]), (name, "full"))
                assert "tx" not in view
                continue
            assert_equal((name, view["state"], view["integrity"]), (name, state, "ok"))
            assert "corrupt" not in view
            raw = bytes.fromhex(stored.raw)
            block = from_hex(CBlock(), stored.raw)
            assert_equal(view["original_size"], len(raw))
            assert_equal(view["original_size"] - view["kept_size"], PAIR * stored.pairs)
            assert_equal([tx["txid"] for tx in view["tx"]], stored.txids)
            assert_equal([tx["wtxid"] for tx in view["tx"]], stored.wtxids)
            kinds = []
            for index, tx in enumerate(view["tx"]):
                for body in tx.get("moved", []):
                    # The view names the element, and the offset is where its bytes are in the complete block.
                    stack = block.vtx[index].wit.vtxinwit[body["vin"]].scriptWitness.stack
                    element = stack[body["witness_index"]]
                    assert_equal(body["size"], BODY_SIZE[body["kind"]])
                    assert_equal(len(element), body["size"] + (1 if body["kind"] == "signature" else 0))
                    assert_equal(raw[body["offset"]:body["offset"] + body["size"]], element[:body["size"]])
                    assert_equal(body["witness_script"], stack[-1].hex())
                    kinds.append(body["kind"])
            assert_equal(sorted(kinds), ["pubkey"] * stored.pairs + ["signature"] * stored.pairs)

    def request_block(self, block_hash):
        """Ask node 0 for a block as a peer would. Returns the block, or None if the node hangs up instead."""
        peer = self.nodes[0].add_p2p_connection(P2PInterface())
        peer.send_message(msg_getdata([CInv(MSG_BLOCK | MSG_WITNESS_FLAG, int(block_hash, 16))]))
        peer.wait_until(lambda: not peer.is_connected or "block" in peer.last_message, check_connected=False)
        block = peer.last_message["block"].block if "block" in peer.last_message else None
        self.nodes[0].disconnect_p2ps()
        return block

    def run_test(self):
        node = self.nodes[0]
        self.keys = [PQKey(*mldsa.keygen(bytes([i + 1]) * 32)) for i in range(3)]
        self.ec = ECKey()
        self.ec.generate()
        ec_pubkey = self.ec.get_pubkey().get_bytes()
        self.next_coinbase = 1
        self.output_count = 0
        key0, key1 = self.keys[0], self.keys[1]
        single0, single1 = single_script(key0.pk), single_script(key1.pk)
        dual = dual_script(ec_pubkey, key0.pk)
        two_of_three = multisig_script([key.pk for key in self.keys], 2)
        drop_single = CScript([OP_DROP, sha256(key0.pk), OP_CHECKSIG])
        # A script of the size of a public key that uses none.
        long_script = CScript([bytes(75), OP_DROP] * 25 + [bytes(24), OP_DROP, OP_TRUE])
        assert_equal(len(long_script), mldsa.PUBKEY_SIZE)

        self.mine_to(PURITY_HEIGHT)
        coins = self.fund([single0, single0, single1, single0, single0, single1, dual, dual, two_of_three, two_of_three,
                           drop_single, long_script, single1, single1])
        self.mine_to(SHARED_HEIGHT)

        self.log.info("Mine blocks with every kind of spend")
        self.blocks = {}
        # Blocks of the first block file, which holds nothing to split.
        for height in (1, 100, PURITY_HEIGHT + 1):
            self.blocks[f"early{height}"] = self.remember(node.getblockhash(height), 0)
        self.blocks["single"] = self.store([self.spend_single(coins[0], key0)], 1)
        tx = self.spend([coins[7]])
        sighash = SegwitV0SignatureHash(dual, tx, 0, SIGHASH_ALL, coins[7].value)
        tx.wit.vtxinwit[0].scriptWitness.stack = [self.ec.sign_ecdsa(sighash) + bytes([SIGHASH_ALL]), ec_pubkey, b"\x01", dual]
        self.blocks["dual_ec"] = self.store([tx], 0)
        self.blocks["shared"] = self.store([self.spend_shared(coins[1:6], [key0, key1, key0, key0, key1])], 2)
        self.blocks["other"] = self.store([self.spend_single(coins[10], key0, extra=[b"\x07"])], 0)
        self.blocks["dual_pq"] = self.store([self.spend_single(coins[6], key0, extra=[b""])], 1)
        tx = self.spend([coins[11]])
        tx.wit.vtxinwit[0].scriptWitness.stack = [long_script]
        self.blocks["long"] = self.store([tx], 0)
        self.blocks["multisig"] = self.store([self.spend_multisig(coins[8], self.keys, {0, 2})], 2)
        self.blocks["two"] = self.store([self.spend_single(coins[12], key1), self.spend_multisig(coins[9], self.keys, {1, 2})], 3)
        first = [name for name in self.blocks if not name.startswith("early")]
        # They share one block file, the second, which the rest of the test relies on.
        self.first_file = self.file_of(self.blocks["single"].hash)
        assert_equal({self.file_of(self.blocks[name].hash) for name in first}, {self.first_file})
        assert self.file_of(self.blocks["early1"].hash) < self.first_file

        self.log.info("B01: nothing is converted while the blocks are not buried")
        assert_equal(node.processpqstorage(), {"converted_blocks": 0, "pruned_blocks": 0})
        assert_equal(self.info()["mode"], "split")
        # Fill the file, and put one more spend into the next one.
        while self.file_of(node.getbestblockhash()) == self.first_file:
            self.mine(1)
        last_of_first_file = node.getblockcount() - 1
        self.first_file_heights = range(self.blocks["single"].height, last_of_first_file + 1)
        self.blocks["late"] = self.store([self.spend_single(coins[13], key1)], 1)
        self.late_file = self.file_of(self.blocks["late"].hash)
        assert self.late_file > self.first_file
        self.sync_blocks()

        self.log.info("B01: a file is converted when its last block is exactly the retention depth below the tip")
        self.mine(last_of_first_file + KEEP - 1 - node.getblockcount())
        node.processpqstorage()
        assert_equal(self.info()["split_blocks"], 0)
        assert (node.blocks_path / f"blk{self.first_file:05}.dat").exists()
        assert_equal(node.getpqblockview(self.blocks["single"].hash)["state"], "full")
        assert_equal(self.file_of(self.blocks["single"].hash), self.first_file)
        self.mine(1)
        assert_equal(node.getblockcount(), last_of_first_file + KEEP)
        size_before = node.getblockchaininfo()["size_on_disk"]
        node.processpqstorage()
        assert_equal(self.info()["split_blocks"], sum(1 for name in first if self.blocks[name].pairs))
        assert not (node.blocks_path / f"blk{self.first_file:05}.dat").exists()
        self.assert_views("split", names=first)
        assert_equal(node.getpqblockview(self.blocks["late"].hash)["state"], "full")
        # The file is gone for those who look at block files, and what replaced it is counted in its place:
        # the same blocks, a few hundred bytes of record overhead for each split one.
        assert_raises_rpc_error(-1, "kept by post-quantum witness storage", node.getblocklocations, self.blocks["single"].hash, 1)
        assert_raises_rpc_error(-1, "was replaced by post-quantum witness storage", node.getblockfileinfo, self.first_file)
        assert abs(node.getblockchaininfo()["size_on_disk"] - size_before) < 4096

        self.log.info("B01: split what validation recorded, copy the rest")
        for _ in range(12):
            if self.info()["split_blocks"] == len(self.with_pairs()):
                break
            self.mine(50)
            node.processpqstorage()
        info = self.info()
        split = len(self.with_pairs())
        total_pairs = sum(stored.pairs for stored in self.blocks.values())
        assert_equal((info["split_blocks"], info["pruned_blocks"], info["corrupt"], info["refill"]), (split, 0, [], []))
        assert info["copied_blocks"] > 0
        assert_equal(info["earliest_complete_height"], 0)
        self.assert_complete()
        self.assert_views("split")
        files = self.pq_files()
        converted = sorted({int(name[3:8]) for name in files})
        assert self.first_file in converted and self.late_file in converted and 0 in converted
        for number in converted:
            assert not (node.blocks_path / f"blk{number:05}.dat").exists()
            assert (node.blocks_path / f"rev{number:05}.dat").exists()
        assert not any(name.endswith(".tmp") for name in os.listdir(self.pq_dir()))
        # Bodies take 5261 bytes a pair and 72 bytes a block, in one body file for each block file.
        assert_equal(sorted(name for name in files if name.startswith("pqw")), [f"pqw{self.first_file:05}.dat", f"pqw{self.late_file:05}.dat"])
        body_size = sum(os.path.getsize(self.pq_dir() / name) for name in files if name.startswith("pqw"))
        assert_equal(body_size, PAIR * total_pairs + 72 * split)

        self.log.info("B06: a split node serves complete history, to RPC and to peers, also after a restart")
        assert "NETWORK" in node.getnetworkinfo()["localservicesnames"]
        stored = self.blocks["shared"]
        assert_equal(node.getrawtransaction(stored.txids[1], True, stored.hash)["hash"], stored.wtxids[1])
        for name in ("shared", "dual_ec", "early1", "late"):
            assert_equal(self.request_block(self.blocks[name].hash).serialize().hex(), self.blocks[name].raw)
        self.restart(0, "split")
        self.assert_complete()
        assert_equal(self.request_block(self.blocks["two"].hash).serialize().hex(), self.blocks["two"].raw)
        self.connect_nodes(0, 1)
        # A block the node has only the header of is neither full nor split.
        header = CBlockHeader(self.make_block())
        node.submitheader(header.serialize().hex())
        header.rehash()
        assert_equal(node.getpqblockview(header.hash)["state"], "missing")

        self.log.info("B02: without a validation record a block is kept whole")
        self.sync_blocks(self.nodes[1:])
        self.restart(2, "split")
        self.nodes[2].processpqstorage()
        info = self.info(2)
        assert_equal(info["split_blocks"], 0)
        assert info["copied_blocks"] > 0
        self.assert_complete(2)
        self.restart(2, "off")
        assert_equal(sorted(self.nodes[2].exportpqstorage()["exported_files"]), converted)
        assert_equal(self.pq_files(2), [])
        self.assert_complete(2)
        # What startup once set aside does not make the directory count as in use.
        os.makedirs(self.pq_dir(2) / "quarantine", exist_ok=True)
        (self.pq_dir(2) / "quarantine" / "blk00999.dat").write_bytes(b"stray")
        self.restart_node(2, extra_args=self.base_args + ["-txindex"])
        self.assert_complete(2)
        self.restart(2, "off")
        self.connect_nodes(1, 2)

        self.test_damage()
        self.test_export_and_crashes(converted)
        self.test_prune(total_pairs)
        self.test_startup_options()
        self.test_restore()
        self.test_reorganization()

    def repair(self):
        """Give node 0 a complete copy of every block it reports as unreadable."""
        node = self.nodes[0]
        for block_hash in self.info()["corrupt"]:
            node.submitblock(self.nodes[1].getblock(block_hash, 0))
        assert_equal(self.info()["corrupt"], [])
        self.assert_complete()

    def test_damage(self):
        self.log.info("B03: damaged, missing and stray files, and repair from a complete copy")
        node = self.nodes[0]
        first = [stored for name, stored in self.blocks.items() if not name.startswith("early") and name != "late"]
        split_start = ["-pqwitnessstorage=split"]
        body_file = self.pq_dir() / f"pqw{self.first_file:05}.dat"
        kept_file = self.pq_dir() / f"blk{self.first_file:05}.dat"
        full_file = self.pq_dir() / f"ful{self.first_file:05}.dat"

        self.stop_node(0)
        for path in (body_file, full_file):
            damaged = bytearray(path.read_bytes())
            damaged[len(damaged) // 2] ^= 1
            path.write_bytes(damaged)
        (self.pq_dir() / "blk00999.dat").write_bytes(b"stray")
        (self.pq_dir() / "pqw00998.dat.tmp").write_bytes(b"unfinished")
        self.start_node(0, extra_args=self.base_args + split_start)
        # Nothing has read the damaged records yet. invalidateblock reads every converted block it
        # would have to disconnect, finds the two, and disconnects nothing.
        assert_equal(self.info()["corrupt"], [])
        tip = node.getbestblockhash()
        assert_raises_rpc_error(-20, "deleted or damaged post-quantum witness data", node.invalidateblock, self.blocks["single"].hash)
        assert_equal(node.getbestblockhash(), tip)
        assert_equal(len(self.info()["corrupt"]), 2)
        assert_equal(sorted(item["hash"] for item in self.info()["refill"]), sorted(self.info()["corrupt"]))
        # One body record and one copied block are damaged. Each block of the file either reads
        # as the archive node has it or does not read at all; none is served changed.
        failed = []
        for height in self.first_file_heights:
            block_hash = self.nodes[1].getblockhash(height)
            try:
                assert_equal(node.getblock(block_hash, 0), self.nodes[1].getblock(block_hash, 0))
            except AssertionError:
                raise
            except Exception:
                failed.append(block_hash)
        assert_equal(len(failed), 2)
        assert_equal(sorted(self.info()["corrupt"]), sorted(failed))
        split_hashes = {stored.hash: stored for stored in self.with_pairs()}
        failed_split = [split_hashes[block_hash] for block_hash in failed if block_hash in split_hashes]
        assert_equal(len(failed_split), 1)
        failed = [failed_split[0]] + [block_hash for block_hash in failed if block_hash not in split_hashes]
        view = node.getpqblockview(failed[0].hash)
        assert_equal((view["state"], view["corrupt"], view["integrity"]), ("split", True, "ok"))
        view = node.getpqblockview(failed[1])
        assert_equal((view["state"], view["corrupt"]), ("full", True))
        assert_equal(self.request_block(failed[0].hash), None)
        assert_equal(self.request_block(failed[1]), None)
        # The stray file is set aside and the unfinished one removed.
        assert (self.pq_dir() / "quarantine" / "blk00999.dat").exists()
        assert not (self.pq_dir() / "blk00999.dat").exists()
        assert not (self.pq_dir() / "pqw00998.dat.tmp").exists()
        # A block that is fine is left alone. The damaged one is fetched from a peer again.
        assert_equal(node.submitblock(self.nodes[1].getblock(self.blocks["late"].hash, 0)), "duplicate")
        self.connect_nodes(0, 1)
        assert_raises_rpc_error(-1, "Block already downloaded", node.getblockfrompeer, self.blocks["late"].hash, node.getpeerinfo()[0]["id"])
        node.getblockfrompeer(failed[0].hash, node.getpeerinfo()[0]["id"])
        node.getblockfrompeer(failed[1], node.getpeerinfo()[0]["id"])
        self.wait_until(lambda: self.info()["corrupt"] == [])
        assert_equal(self.info()["refill"], [])
        for height in self.first_file_heights:
            block_hash = self.nodes[1].getblockhash(height)
            assert_equal(node.getblock(block_hash, 0), self.nodes[1].getblock(block_hash, 0))
        self.assert_complete()
        assert_equal(node.getpqblockview(failed[0].hash)["state"], "split")

        # A file that is away for one run and back for the next: the blocks are reported while
        # it is away and read again when it is back.
        self.stop_node(0)
        aside = node.blocks_path.parent / "aside"  # not in pqv1, where startup would set it aside itself
        kept_file.rename(aside)
        self.start_node(0, extra_args=self.base_args + split_start)
        assert_equal(len(self.info()["corrupt"]), sum(1 for stored in first if stored.pairs))
        self.stop_node(0)
        aside.rename(kept_file)
        self.start_node(0, extra_args=self.base_args + split_start)
        assert_equal(self.info()["corrupt"], [])
        self.assert_complete()

        # A file that cannot be opened just now is no fault of the blocks in it: nothing is
        # disconnected, nothing is marked, and it works when the file can be opened again.
        # In the place of the file is something that is there and cannot be opened as a file:
        # a directory on Windows, a socket elsewhere.
        full_file.rename(aside)
        if sys.platform == "win32":
            full_file.mkdir()
        else:
            directory = os.getcwd()
            os.chdir(self.pq_dir())
            blocker = socket.socket(socket.AF_UNIX)
            blocker.bind(full_file.name)
            os.chdir(directory)
        tip = node.getbestblockhash()
        assert_raises_rpc_error(-20, "could not be read", node.invalidateblock, self.blocks["single"].hash)
        assert_equal(node.getbestblockhash(), tip)
        assert_equal((self.info()["corrupt"], self.info()["refill"]), ([], []))
        if sys.platform == "win32":
            full_file.rmdir()
        else:
            blocker.close()
            full_file.unlink()
        aside.rename(full_file)
        self.assert_complete()

        # A missing file of a split block is a fault, reported at startup; the node starts also
        # when asked to verify every block, no longer says it has all of history, and will not
        # disconnect a block it cannot read.
        self.stop_node(0)
        kept_file.unlink()
        self.start_node(0, extra_args=self.base_args + split_start + ["-checkblocks=0"])
        unreadable = sorted(stored.hash for stored in first if stored.pairs)
        assert_equal(sorted(self.info()["corrupt"]), unreadable)
        assert "NETWORK" not in node.getnetworkinfo()["localservicesnames"]
        assert_raises_rpc_error(-1, None, node.getblock, self.blocks["single"].hash, 0)
        tip = node.getbestblockhash()
        assert_raises_rpc_error(-20, "deleted or damaged post-quantum witness data", node.invalidateblock, self.blocks["single"].hash)
        assert_equal(node.getbestblockhash(), tip)
        assert_equal(sorted(item["hash"] for item in self.info()["refill"]), unreadable)
        self.repair()
        assert_equal(self.info()["refill"], [])
        self.assert_views("split")

        # A copy file cut short: every block in it is unreadable. Repairing one and restarting
        # must not make the others read as something else, or be forgotten.
        self.stop_node(0)
        full_file.write_bytes(full_file.read_bytes()[:100])
        self.start_node(0, extra_args=self.base_args + split_start)
        corrupt = sorted(self.info()["corrupt"])
        copied = [stored for stored in first if not stored.pairs]
        assert len(corrupt) > len(copied) >= 3
        assert all(stored.hash in corrupt for stored in copied)
        assert_equal(node.getpqblockview(copied[0].hash)["corrupt"], True)
        node.submitblock(self.nodes[1].getblock(copied[1].hash, 0))
        assert_equal(node.getblock(copied[1].hash, 0), copied[1].raw)
        # Not even a hard stop right after the repair makes the node forget the others.
        node.kill_process()
        self.start_node(0, extra_args=self.base_args + split_start)
        assert_equal(sorted(self.info()["corrupt"]), sorted(set(corrupt) - {copied[1].hash}))
        assert "NETWORK" not in node.getnetworkinfo()["localservicesnames"]
        for stored in (copied[0], copied[2]):
            assert_raises_rpc_error(-1, None, node.getblock, stored.hash, 0)
        assert_equal(node.getblock(copied[1].hash, 0), copied[1].raw)
        self.repair()

        # Blocks that were disconnected and are to be connected again have to be readable too.
        # One of them is damaged while the node is stopped: the node stops in front of it, says
        # which block it needs, and goes on when it gets it.
        self.restart(0, "split")
        tip = node.getbestblockhash()
        node.invalidateblock(self.blocks["single"].hash)
        assert_equal(node.getblockcount(), self.blocks["single"].height - 1)
        self.stop_node(0)
        # The repairs above appended records to the body file; the last one is in use.
        damaged = bytearray(body_file.read_bytes())
        damaged[-100] ^= 1
        body_file.write_bytes(damaged)
        self.start_node(0, extra_args=self.base_args + split_start)
        assert_equal(self.info()["corrupt"], [])
        node.reconsiderblock(self.blocks["single"].hash)
        corrupt = self.info()["corrupt"]
        assert_equal(len(corrupt), 1)
        # It connects what it can read, up to the block before the damaged one.
        assert_equal(node.getblockcount(), node.getblockheader(corrupt[0])["height"] - 1)
        assert node.getblockcount() < node.getblockheader(tip)["height"]
        assert_equal([item["hash"] for item in self.info()["refill"]], corrupt)
        assert not any(item["status"] == "invalid" for item in node.getchaintips())
        node.submitblock(self.nodes[1].getblock(corrupt[0], 0))
        self.wait_until(lambda: node.getbestblockhash() == tip)
        assert_equal((self.info()["corrupt"], self.info()["refill"]), ([], []))

        self.restart(0, "split")
        assert_equal(self.info()["corrupt"], [])
        assert "NETWORK" in node.getnetworkinfo()["localservicesnames"]
        self.assert_complete()
        self.assert_views("split")
        self.connect_nodes(0, 1)

    def crash(self, mode, point, call, file=None):
        """Restart node 0 so that it exits at the given step, optionally only while
        it works on the given block file, and make it get there."""
        node = self.nodes[0]
        self.restart(0, mode, [f"-pqstoragecrashpoint={point}"] + ([f"-pqstoragecrashfile={file}"] if file is not None else []))
        try:
            call()
        except Exception:
            pass
        node.wait_until_stopped(expect_error=True, expected_stderr=f"Post-quantum witness storage: test crash point {point}")

    def test_export_and_crashes(self, converted):
        self.log.info("B04, B06: export to the original format, and a stop at every step")
        node = self.nodes[0]
        split = self.info()["split_blocks"]
        # Stop while the file with kept and body records is worked on; the file before it is done by then.
        target = self.first_file
        for split_point, export_point in ((1, None), (2, 7), (3, 8), (4, None)):
            # Back to original files.
            if export_point:
                self.crash("off", export_point, lambda: node.exportpqstorage(), file=target)
                self.restart(0, "off")
                self.assert_complete()
                self.assert_views("split", names=["late"])
            else:
                self.restart(0, "off")
            assert_raises_rpc_error(-1, "Post-quantum witness storage is off.", node.processpqstorage)
            node.exportpqstorage()
            assert_equal((self.info()["split_blocks"], self.info()["copied_blocks"], self.pq_files()), (0, 0, []))
            for number in converted:
                assert (node.blocks_path / f"blk{number:05}.dat").exists()
            self.assert_complete()
            self.restart(0, "off")
            self.assert_complete()
            assert_equal(self.file_of(self.blocks["single"].hash), target)

            # Split again, stopping at one step.
            self.crash("split", split_point, lambda: node.processpqstorage(), file=target)
            self.restart(0, "split")
            assert_equal(self.info()["corrupt"], [])
            self.assert_complete()
            assert not any(name.endswith(".tmp") for name in os.listdir(self.pq_dir()))
            node.processpqstorage()
            assert_equal(self.info()["split_blocks"], split)
            self.assert_complete()
        self.assert_views("split")
        self.connect_nodes(0, 1)

    def test_prune(self, total_pairs):
        self.log.info("B04: deleting, with a stop before the removal in one file and after it in another")
        node = self.nodes[0]
        split = len(self.with_pairs())
        size_before = node.getblockchaininfo()["size_on_disk"]
        first = [name for name in self.blocks if not name.startswith("early") and name != "late"]
        # Step 11 lies between the marker of deleted bodies and the manifest that says so. A stop
        # there leaves the marker and nothing deleted; the next start removes the marker again.
        self.crash("prune", 11, lambda: node.processpqstorage(), file=self.first_file)
        assert (self.pq_dir() / "PRUNED").exists()
        assert (self.pq_dir() / f"pqw{self.first_file:05}.dat").exists()
        self.restart(0, "split")
        assert not (self.pq_dir() / "PRUNED").exists()
        assert_equal(self.info()["pruned_blocks"], 0)
        self.assert_views("split")
        self.assert_complete()

        # While blocks are being disconnected no pass runs: it would delete bodies that the
        # operation still has to read. Step 10 makes invalidateblock flush completely after the
        # first block, which is when a pass would otherwise run.
        self.restart(0, "prune", ["-pqstoragecrashpoint=10"])
        tip = node.getbestblockhash()
        target = self.blocks["single"]
        node.invalidateblock(target.hash)
        assert_equal(node.getblockcount(), target.height - 1)
        assert_equal(self.info()["pruned_blocks"], 0)
        self.assert_views("split")
        node.reconsiderblock(target.hash)
        self.wait_until(lambda: node.getbestblockhash() == tip)
        self.assert_complete()
        # Stopping the node would run a pass; the next steps want to be there when it does.
        node.kill_process()

        self.start_node(0, extra_args=self.base_args + ["-pqwitnessstorage=prune", "-pqstoragecrashpoint=5", f"-pqstoragecrashfile={self.first_file}"])
        self.assert_complete()
        try:
            node.processpqstorage()
        except Exception:
            pass
        node.wait_until_stopped(expect_error=True, expected_stderr="Post-quantum witness storage: test crash point 5")
        # The manifest says deleted although the body file is still there: startup removes it.
        assert (self.pq_dir() / f"pqw{self.first_file:05}.dat").exists()
        self.restart(0, "prune", ["-pqstoragecrashpoint=6", f"-pqstoragecrashfile={self.late_file}"])
        assert not (self.pq_dir() / f"pqw{self.first_file:05}.dat").exists()
        assert_equal(self.info()["corrupt"], [])
        self.assert_views("pruned", names=first)
        try:
            node.processpqstorage()
        except Exception:
            pass
        node.wait_until_stopped(expect_error=True, expected_stderr="Post-quantum witness storage: test crash point 6")
        assert not (self.pq_dir() / f"pqw{self.late_file:05}.dat").exists()
        # Verification at startup goes back as far as there is data, not further.
        self.restart(0, "prune", ["-checkblocks=0"])
        node.processpqstorage()

        self.log.info("B06: what a node with deleted bodies answers")
        info = self.info()
        assert_equal((info["mode"], info["split_blocks"], info["pruned_blocks"], info["corrupt"]), ("prune", 0, split, []))
        assert_equal(info["released_bytes"], PAIR * total_pairs + 72 * split)
        assert not any(name.startswith("pqw") for name in self.pq_files())
        assert (self.pq_dir() / "PRUNED").exists()
        # Every block above the highest one with deleted bodies is complete.
        assert_equal(info["earliest_complete_height"], self.blocks["late"].height + 1)
        assert node.getblockchaininfo()["size_on_disk"] <= size_before - PAIR * total_pairs
        assert_equal(node.verifychain(4, 6), True)
        self.assert_views("pruned")
        for stored in self.blocks.values():
            assert_equal(node.getblockheader(stored.hash)["hash"], stored.hash)
            if stored.pairs:
                assert_raises_rpc_error(-1, ERR_DELETED, node.getblock, stored.hash, 0)
                assert_raises_rpc_error(-1, ERR_DELETED, node.getblock, stored.hash, 2)
                assert_raises_rpc_error(-1, "Block not available", node.getrawtransaction, stored.txids[1], True, stored.hash)
            else:
                assert_equal(node.getblock(stored.hash, 0), stored.raw)
        services = node.getnetworkinfo()["localservicesnames"]
        assert "NETWORK" not in services
        assert "NETWORK_LIMITED" in services
        # A peer gets recent blocks, is hung up on for a block with deleted bodies, and is
        # not told about old blocks when it asks what the node has.
        tip = node.getbestblockhash()
        assert_equal(self.request_block(tip).serialize().hex(), node.getblock(tip, 0))
        assert_equal(self.request_block(self.blocks["shared"].hash), None)
        peer = node.add_p2p_connection(P2PInterface())
        locator = CBlockLocator()
        locator.vHave = [int(node.getblockhash(0), 16)]
        request = msg_getblocks()
        request.locator = locator
        peer.send_and_ping(request)
        announced = {item.hash for item in peer.last_message["inv"].inv} if "inv" in peer.last_message else set()
        assert not announced & {int(stored.hash, 16) for stored in self.blocks.values()}
        node.disconnect_p2ps()
        # The chain state is unaffected, and new blocks are validated and relayed as before.
        assert_equal(node.gettxoutsetinfo()["height"], node.getblockcount())
        self.connect_nodes(0, 1)
        self.generatetoaddress(node, 1, ADDRESS_BCRT1_UNSPENDABLE, sync_fun=lambda: self.sync_blocks(self.nodes[:2]))
        # Nothing can be exported while bodies are missing.
        self.restart(0, "off")
        exported = node.exportpqstorage()
        assert self.first_file in exported["incomplete_files"] and self.late_file in exported["incomplete_files"]
        assert_equal(self.info()["pruned_blocks"], split)

        self.log.info("B04: restore, export and a hard stop before anything else is written")
        for stored in self.with_pairs():
            node.submitblock(self.nodes[1].getblock(stored.hash, 0))
        assert_equal(self.info()["pruned_blocks"], 0)
        assert_equal(node.exportpqstorage()["incomplete_files"], [])
        node.kill_process()
        self.start_node(0, extra_args=self.base_args)
        self.assert_complete()
        assert_equal(node.getpqblockview(self.blocks["single"].hash)["state"], "full")
        self.connect_nodes(0, 1)
        self.generatetoaddress(node, 1, ADDRESS_BCRT1_UNSPENDABLE, sync_fun=lambda: self.sync_blocks(self.nodes[:2]))
        # Back to deleted bodies for what follows.
        self.restart(0, "prune")
        node.processpqstorage()
        assert_equal((self.info()["split_blocks"], self.info()["pruned_blocks"]), (0, split))
        self.connect_nodes(0, 1)

    def test_startup_options(self):
        self.log.info("B06: options that do not go together")
        node = self.nodes[0]
        self.stop_node(0)
        prune = self.base_args + ["-pqwitnessstorage=prune"]
        for args, message in (
            (prune + ["-txindex"], "Post-quantum witness storage is incompatible with -txindex."),
            (prune + ["-prune=1"], "(-pqwitnessstorage cannot be combined with -prune|-prune cannot be used while blocks are kept by post-quantum witness storage)"),
            (self.base_args + ["-prune=1"], "-prune cannot be used while blocks are kept by post-quantum witness storage"),
            (self.base_args + ["-txindex"], "Post-quantum witness storage is incompatible with -txindex."),
            (prune + ["-reindex"], "-reindex cannot rebuild from blocks kept by post-quantum witness storage"),
            (prune + ["-reindex=auto"], "-reindex cannot rebuild from blocks kept by post-quantum witness storage"),
            (prune + ["-reindex-chainstate"], "-reindex-chainstate needs complete blocks"),
            (prune + ["-pqwitnesskeep=290"], "-pqwitnesskeep cannot be below 291."),
            (self.base_args + ["-pqwitnessstorage=fast"], "Invalid value \\(fast\\) for -pqwitnessstorage"),
        ):
            node.assert_start_raises_init_error(args, message, match=ErrorMatch.PARTIAL_REGEX)
        # Turning the mode off does not bring history back, and the node knows it.
        self.start_node(0, extra_args=self.base_args)
        assert_equal(self.info()["mode"], "off")
        assert_raises_rpc_error(-1, ERR_DELETED, node.getblock, self.blocks["single"].hash, 0)
        assert "NETWORK" not in node.getnetworkinfo()["localservicesnames"]
        self.restart(0, "prune")
        self.connect_nodes(0, 1)

    def test_restore(self):
        self.log.info("B05: a block with deleted bodies cannot be disconnected, and is restored from a complete copy")
        node, archive = self.nodes[0], self.nodes[1]
        stored = self.blocks["single"]
        pruned = len(self.with_pairs())
        tip = node.getbestblockhash()
        assert_raises_rpc_error(-20, "deleted or damaged post-quantum witness data", node.invalidateblock, stored.hash)
        assert_equal(node.getbestblockhash(), tip)
        refill = self.info()["refill"]
        assert_equal(sorted(item["hash"] for item in refill), sorted(block.hash for block in self.with_pairs()))

        # A block with the same header and another witness is not the block.
        changed = copy.deepcopy(from_hex(CBlock(), stored.raw))
        signature = bytearray(changed.vtx[1].wit.vtxinwit[0].scriptWitness.stack[0])
        signature[100] ^= 1
        changed.vtx[1].wit.vtxinwit[0].scriptWitness.stack[0] = bytes(signature)
        node.submitblock(changed.serialize().hex())
        assert_equal(node.getpqblockview(stored.hash)["state"], "pruned")
        assert_equal(node.getbestblockhash(), tip)
        assert not any(item["status"] == "invalid" for item in node.getchaintips())

        # Stopped after the bodies are written and before the manifest says so: still deleted.
        self.crash("prune", 9, lambda: node.submitblock(archive.getblock(stored.hash, 0)))
        self.restart(0, "prune")
        assert_equal(node.getpqblockview(stored.hash)["state"], "pruned")
        assert_equal(self.info()["corrupt"], [])

        # A failure to store the copy is the node's own: the block stays as it is and nothing is blamed.
        body_file = self.pq_dir() / f"pqw{self.first_file:05}.dat"
        os.mkdir(body_file)
        with node.assert_debug_log(["Cannot restore block"]):
            node.submitblock(archive.getblock(stored.hash, 0))
        assert_equal(node.getpqblockview(stored.hash)["state"], "pruned")
        assert not any(item["status"] == "invalid" for item in node.getchaintips())
        os.rmdir(body_file)

        # The block as a peer sends it when asked.
        self.connect_nodes(0, 1)
        node.getblockfrompeer(stored.hash, node.getpeerinfo()[0]["id"])
        self.wait_until(lambda: node.getpqblockview(stored.hash)["state"] == "split")
        assert_equal(node.getblock(stored.hash, 0), stored.raw)
        assert_equal(self.info()["pruned_blocks"], pruned - 1)
        # A restored block stays, in this run and after a restart.
        node.processpqstorage()
        assert_equal(node.getblock(stored.hash, 0), stored.raw)
        self.restart(0, "prune")
        node.processpqstorage()
        assert_equal(node.getblock(stored.hash, 0), stored.raw)
        assert_equal(self.info()["pruned_blocks"], pruned - 1)
        self.connect_nodes(0, 1)

    def test_reorganization(self):
        self.log.info("B05: a chain with more work waits until the blocks to disconnect are restored")
        node, archive, other = self.nodes
        self.sync_blocks()
        tip = node.getbestblockhash()
        height = node.getblockcount()
        self.disconnect_nodes(1, 2)
        # The fork point has a block with deleted bodies below it ("shared") and others above.
        fork = self.blocks["dual_pq"]
        assert_equal(node.getpqblockview(self.blocks["shared"].hash)["state"], "pruned")
        above = sorted(stored.hash for stored in self.with_pairs() if stored.height >= fork.height)
        assert_equal(len(above), 4)
        other.invalidateblock(fork.hash)
        assert_equal(other.getblockcount(), fork.height - 1)
        self.generatetoaddress(other, height - fork.height + 6, ADDRESS_BCRT1_UNSPENDABLE, sync_fun=self.no_op)
        other_tip = other.getbestblockhash()

        self.connect_nodes(0, 2)
        # Node 0 gets the whole competing chain and stays where it is.
        self.wait_until(lambda: any(item["hash"] == other_tip and item["status"] in ("valid-headers", "valid-fork")
                                    for item in node.getchaintips()), timeout=120)
        self.wait_until(lambda: sorted(item["hash"] for item in self.info()["refill"]) == above, timeout=60)
        assert_equal(node.getbestblockhash(), tip)
        # Nothing was marked invalid, and restoring one block of several changes nothing yet.
        with node.assert_debug_log(["Cannot switch to chain"]):
            node.submitblock(archive.getblock(above[0], 0))
        assert not any(item["status"] == "invalid" for item in node.getchaintips())
        assert_equal(node.getbestblockhash(), tip)
        # A restart in between keeps what was restored and asks for the rest again.
        self.restart(0, "prune")
        node.processpqstorage()
        self.connect_nodes(0, 2)
        self.wait_until(lambda: sorted(item["hash"] for item in self.info()["refill"]) == above[1:], timeout=60)
        assert_equal(node.getbestblockhash(), tip)
        # With the block below the fork point restored as well, the candidate waits with nothing
        # missing among its ancestors, which the block index check treats separately.
        node.submitblock(archive.getblock(self.blocks["shared"].hash, 0))
        assert_equal(node.getpqblockview(self.blocks["shared"].hash)["state"], "split")
        assert_equal(node.getbestblockhash(), tip)
        assert_equal(sorted(item["hash"] for item in self.info()["refill"]), above[1:])

        for block_hash in above[1:]:
            node.submitblock(archive.getblock(block_hash, 0))
        # With every block restored the node switches.
        self.wait_until(lambda: node.getbestblockhash() == other_tip, timeout=120)
        assert_equal(self.info()["refill"], [])
        assert_equal(node.gettxoutsetinfo()["bestblock"], other_tip)

        self.log.info("B06: with every block restored the datadir is complete again and leaves the mode")
        assert_equal(self.info()["pruned_blocks"], 0)
        self.assert_complete()
        self.restart(0, "split")
        self.assert_complete()
        assert "NETWORK" in node.getnetworkinfo()["localservicesnames"]
        self.restart(0, "off")
        assert_equal(node.exportpqstorage()["incomplete_files"], [])
        assert_equal(self.pq_files(), [])
        assert not (self.pq_dir() / "PRUNED").exists()
        self.assert_complete()


if __name__ == '__main__':
    PQCStorageTest(__file__).main()
