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
import struct

from test_framework.address import ADDRESS_BCRT1_UNSPENDABLE
from test_framework.blocktools import add_witness_commitment, create_block, create_coinbase
from test_framework.crypto import mldsa
from test_framework.key import ECKey
from test_framework.messages import (
    COIN,
    COutPoint,
    CTransaction,
    CTxIn,
    CTxInWitness,
    CTxOut,
    from_hex,
    CBlock,
    ser_compact_size,
    sha256,
)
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
PAIR = mldsa.SIGNATURE_SIZE + mldsa.PUBKEY_SIZE  # 5261 bytes moved per pair
ERR_DELETED = "Block not available (post-quantum witness data deleted)"

PQKey = namedtuple("PQKey", "pk sk")
Coin = namedtuple("Coin", "outpoint value script script_pubkey")
Stored = namedtuple("Stored", "hash raw txids wtxids pairs")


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

    def store(self, txs, pairs):
        """Mine the transactions and remember the block as it is before any conversion."""
        block = self.accept_block(txs)
        raw = self.nodes[0].getblock(block.hash, 0)
        assert_equal(raw, block.serialize().hex())
        return Stored(block.hash, raw, [tx.rehash() for tx in block.vtx], [tx.getwtxid() for tx in block.vtx], pairs)

    # Looking at the storage

    def pq_dir(self, index=0):
        return self.nodes[index].blocks_path / "pqv1"

    def pq_files(self, index=0):
        return sorted(name for name in os.listdir(self.pq_dir(index)) if name.endswith(".dat")) if self.pq_dir(index).exists() else []

    def info(self, index=0):
        return self.nodes[index].getpqstorageinfo()

    def assert_complete(self, index=0):
        """Every remembered block reads back byte for byte."""
        for stored in self.blocks.values():
            assert_equal(self.nodes[index].getblock(stored.hash, 0), stored.raw)

    def assert_views(self, state):
        for name, stored in self.blocks.items():
            view = self.nodes[0].getpqblockview(stored.hash)
            if stored.pairs == 0:
                # Without a recognized script the block is complete, in the original or in a copied file.
                assert_equal(view["state"], "full")
                continue
            assert_equal((name, view["state"], view["integrity"]), (name, state, "ok"))
            assert_equal(view["original_size"], len(stored.raw) // 2)
            assert_equal(view["original_size"] - view["kept_size"], PAIR * stored.pairs)
            assert_equal([tx["txid"] for tx in view["tx"]], stored.txids)
            assert_equal([tx["wtxid"] for tx in view["tx"]], stored.wtxids)
            moved = [body for tx in view["tx"] for body in tx.get("moved", [])]
            assert_equal(sorted(body["kind"] for body in moved), ["pubkey"] * stored.pairs + ["signature"] * stored.pairs)
            assert_equal(sum(body["size"] for body in moved), PAIR * stored.pairs)
            for body in moved:
                # The bytes at the offset are the ones the complete block has there.
                assert body["offset"] + body["size"] <= view["original_size"]
                assert len(body["witness_script"]) > 0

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
                           drop_single, long_script, single1])
        self.mine_to(SHARED_HEIGHT)

        self.log.info("Mine blocks with every kind of spend")
        self.blocks = {}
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
        split_names = [name for name, stored in self.blocks.items() if stored.pairs]
        total_pairs = sum(stored.pairs for stored in self.blocks.values())
        pq_top = node.getblockcount()

        self.log.info("B01: nothing is converted while the blocks are not buried")
        assert_equal(node.processpqstorage(), {"converted_blocks": 0, "pruned_blocks": 0})
        assert_equal(self.info()["mode"], "split")
        self.generatetoaddress(node, KEEP - 1, ADDRESS_BCRT1_UNSPENDABLE)
        node.processpqstorage()
        assert_equal(self.info()["split_blocks"], 0)

        self.log.info("B01: split what validation recorded, copy the rest")
        for _ in range(12):
            if self.info()["split_blocks"] == len(split_names):
                break
            self.generatetoaddress(node, 100, ADDRESS_BCRT1_UNSPENDABLE)
            node.processpqstorage()
        info = self.info()
        assert_equal((info["split_blocks"], info["pruned_blocks"], info["corrupt"], info["refill"]), (len(split_names), 0, [], []))
        assert info["copied_blocks"] > 0
        assert_equal(info["earliest_complete_height"], 0)
        self.assert_complete()
        self.assert_views("split")
        files = self.pq_files()
        converted = sorted({int(name[3:8]) for name in files})
        assert len(converted) >= 2, files
        for number in converted:
            assert not (node.blocks_path / f"blk{number:05}.dat").exists()
            assert (node.blocks_path / f"rev{number:05}.dat").exists()
        assert not any(name.endswith(".tmp") for name in os.listdir(self.pq_dir()))
        # Bodies take 5261 bytes a pair and 72 bytes a block in the body files.
        body_size = sum(os.path.getsize(self.pq_dir() / name) for name in files if name.startswith("pqw"))
        assert_equal(body_size, PAIR * total_pairs + 72 * len(split_names))
        # A split node still serves complete history, also to its peers and across a restart.
        assert "NETWORK" in node.getnetworkinfo()["localservicesnames"]
        stored = self.blocks["shared"]
        assert_equal(node.getrawtransaction(stored.txids[1], True, stored.hash)["hash"], stored.wtxids[1])
        self.restart(0, "split")
        self.assert_complete()
        self.connect_nodes(0, 1)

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
        self.connect_nodes(1, 2)

        self.test_damage()
        self.test_export_and_crashes(converted)
        self.test_prune(split_names, total_pairs, pq_top)
        self.test_startup_options()
        self.test_restore()
        self.test_reorganization()

    def test_damage(self):
        self.log.info("B03: damaged, missing and stray files")
        node = self.nodes[0]
        stored = self.blocks["multisig"]
        body_file = next(self.pq_dir() / name for name in self.pq_files() if name.startswith("pqw"))
        self.stop_node(0)
        original = body_file.read_bytes()
        damaged = bytearray(original)
        damaged[len(damaged) // 2] ^= 1
        body_file.write_bytes(damaged)
        (self.pq_dir() / "blk00999.dat").write_bytes(b"stray")
        (self.pq_dir() / "pqw00998.dat.tmp").write_bytes(b"unfinished")
        self.start_node(0, extra_args=self.base_args + ["-pqwitnessstorage=split"])
        failed = []
        for name, block in self.blocks.items():
            try:
                assert_equal(node.getblock(block.hash, 0), block.raw)
            except Exception:
                failed.append(name)
        # One body record is damaged; a block is unreadable, never served changed.
        assert_equal(len(failed), 1)
        assert_equal(self.info()["corrupt"], [self.blocks[failed[0]].hash])
        assert_equal(node.getpqblockview(self.blocks[failed[0]].hash)["integrity"], "ok")
        # The stray file is set aside and the unfinished one removed.
        assert (self.pq_dir() / "quarantine" / "blk00999.dat").exists()
        assert not (self.pq_dir() / "blk00999.dat").exists()
        assert not (self.pq_dir() / "pqw00998.dat.tmp").exists()

        self.stop_node(0)
        body_file.write_bytes(original)
        kept_file = self.pq_dir() / body_file.name.replace("pqw", "blk")
        kept_bytes = kept_file.read_bytes()
        kept_file.unlink()
        self.start_node(0, extra_args=self.base_args + ["-pqwitnessstorage=split"])
        # A missing file of a split block is a fault, reported at startup.
        assert len(self.info()["corrupt"]) >= 1
        assert_raises_rpc_error(-1, None, node.getblock, self.blocks[failed[0]].hash, 0)
        self.stop_node(0)
        kept_file.write_bytes(kept_bytes)
        self.start_node(0, extra_args=self.base_args + ["-pqwitnessstorage=split"])
        assert_equal(self.info()["corrupt"], [])
        self.assert_complete()
        assert_equal(stored.raw, node.getblock(stored.hash, 0))
        self.connect_nodes(0, 1)

    def crash(self, mode, point, call):
        """Restart node 0 so that it exits at the given step, and make it get there."""
        node = self.nodes[0]
        self.restart(0, mode, [f"-pqstoragecrashpoint={point}"])
        try:
            call()
        except Exception:
            pass
        node.wait_until_stopped(expect_error=True, expected_stderr=f"Post-quantum witness storage: test crash point {point}")

    def test_export_and_crashes(self, converted):
        self.log.info("B04, B06: export to the original format, and a stop at every step")
        node = self.nodes[0]
        split = self.info()["split_blocks"]
        for split_point, export_point in ((1, None), (2, 7), (3, 8), (4, None)):
            # Back to original files.
            if export_point:
                self.crash("off", export_point, lambda: node.exportpqstorage())
                self.restart(0, "off")
                self.assert_complete()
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

            # Split again, stopping at one step.
            self.crash("split", split_point, lambda: node.processpqstorage())
            self.restart(0, "split")
            assert_equal(self.info()["corrupt"], [])
            self.assert_complete()
            assert not any(name.endswith(".tmp") for name in os.listdir(self.pq_dir()))
            node.processpqstorage()
            assert_equal(self.info()["split_blocks"], split)
            self.assert_complete()
        self.assert_views("split")
        self.connect_nodes(0, 1)

    def test_prune(self, split_names, total_pairs, pq_top):
        self.log.info("B04: deleting, with a stop before and after the removal")
        node = self.nodes[0]
        self.crash("prune", 5, lambda: node.processpqstorage())
        self.restart(0, "prune")
        assert self.info()["pruned_blocks"] > 0
        assert_equal(self.info()["corrupt"], [])
        node.processpqstorage()
        # Put one block back from the archive, so that there are bodies to delete again.
        stored = self.blocks["single"]
        node.submitblock(self.nodes[1].getblock(stored.hash, 0))
        assert_equal(node.getblock(stored.hash, 0), stored.raw)
        self.crash("prune", 6, lambda: node.processpqstorage())
        self.restart(0, "prune")
        assert_raises_rpc_error(-1, ERR_DELETED, node.getblock, stored.hash, 0)
        node.processpqstorage()

        self.log.info("B06: what a node with deleted bodies answers")
        info = self.info()
        assert_equal((info["mode"], info["split_blocks"], info["pruned_blocks"], info["corrupt"]), ("prune", 0, len(split_names), []))
        assert_equal(info["released_bytes"], PAIR * total_pairs + 72 * len(split_names))
        assert not any(name.startswith("pqw") for name in self.pq_files())
        assert (self.pq_dir() / "PRUNED").exists()
        # Every block above the highest one with deleted bodies is complete.
        assert_equal(info["earliest_complete_height"], pq_top + 1)
        self.assert_views("pruned")
        for name, stored in self.blocks.items():
            header = node.getblockheader(stored.hash)
            assert_equal(header["hash"], stored.hash)
            if stored.pairs:
                assert_raises_rpc_error(-1, ERR_DELETED, node.getblock, stored.hash, 0)
                assert_raises_rpc_error(-1, ERR_DELETED, node.getblock, stored.hash, 2)
                assert_raises_rpc_error(-1, "Block not available", node.getrawtransaction, stored.txids[1], True, stored.hash)
            else:
                assert_equal(node.getblock(stored.hash, 0), stored.raw)
        services = node.getnetworkinfo()["localservicesnames"]
        assert "NETWORK" not in services
        assert "NETWORK_LIMITED" in services
        # The chain state is unaffected, and new blocks are validated and relayed as before.
        assert_equal(node.gettxoutsetinfo()["height"], node.getblockcount())
        self.connect_nodes(0, 1)
        self.generatetoaddress(node, 1, ADDRESS_BCRT1_UNSPENDABLE, sync_fun=lambda: self.sync_blocks(self.nodes[:2]))
        # Nothing can be exported while bodies are missing.
        self.restart(0, "off")
        exported = node.exportpqstorage()
        assert len(exported["incomplete_files"]) > 0
        assert_equal(self.info()["pruned_blocks"], len(split_names))
        self.restart(0, "prune")
        self.connect_nodes(0, 1)

    def test_startup_options(self):
        self.log.info("B06: options that do not go together")
        node = self.nodes[0]
        self.stop_node(0)
        prune = self.base_args + ["-pqwitnessstorage=prune"]
        for extra, message in (
            (["-txindex"], "Post-quantum witness storage is incompatible with -txindex."),
            (["-prune=1"], "-pqwitnessstorage cannot be combined with -prune."),
            (["-reindex"], "-reindex cannot rebuild from blocks kept by post-quantum witness storage"),
            (["-reindex-chainstate"], "-reindex-chainstate needs complete blocks"),
            (["-pqwitnesskeep=290"], "-pqwitnesskeep cannot be below 291."),
            (["-pqwitnessstorage=fast"], "Invalid value \\(fast\\) for -pqwitnessstorage"),
        ):
            node.assert_start_raises_init_error(prune + extra, message, match=ErrorMatch.PARTIAL_REGEX)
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
        tip = node.getbestblockhash()
        assert_raises_rpc_error(-20, "deleted post-quantum witness data", node.invalidateblock, stored.hash)
        assert_equal(node.getbestblockhash(), tip)
        refill = self.info()["refill"]
        assert_equal(len(refill), sum(1 for block in self.blocks.values() if block.pairs))
        assert stored.hash in [item["hash"] for item in refill]

        # A block with the same header and another witness is not the original.
        block = from_hex(CBlock(), stored.raw)
        changed = copy.deepcopy(block)
        signature = bytearray(changed.vtx[1].wit.vtxinwit[0].scriptWitness.stack[0])
        signature[100] ^= 1
        changed.vtx[1].wit.vtxinwit[0].scriptWitness.stack[0] = bytes(signature)
        node.submitblock(changed.serialize().hex())
        assert_equal(node.getpqblockview(stored.hash)["state"], "pruned")
        assert_equal(node.getbestblockhash(), tip)

        # Stopped after the bodies are written and before the manifest says so: still deleted.
        self.crash("prune", 9, lambda: node.submitblock(archive.getblock(stored.hash, 0)))
        self.restart(0, "prune")
        assert_equal(node.getpqblockview(stored.hash)["state"], "pruned")
        assert_equal(self.info()["corrupt"], [])

        node.submitblock(archive.getblock(stored.hash, 0))
        assert_equal(node.getpqblockview(stored.hash)["state"], "split")
        assert_equal(node.getblock(stored.hash, 0), stored.raw)
        assert_equal(self.info()["pruned_blocks"], sum(1 for block in self.blocks.values() if block.pairs) - 1)
        # A pass in the same run leaves the restored block alone.
        node.processpqstorage()
        assert_equal(node.getblock(stored.hash, 0), stored.raw)
        self.connect_nodes(0, 1)

    def test_reorganization(self):
        self.log.info("B05: a chain with more work waits until the blocks to disconnect are restored")
        node, archive, other = self.nodes
        self.sync_blocks()
        tip = node.getbestblockhash()
        height = node.getblockcount()
        self.disconnect_nodes(1, 2)
        fork_height = SHARED_HEIGHT
        other.invalidateblock(other.getblockhash(fork_height + 1))
        assert_equal(other.getblockcount(), fork_height)
        self.generatetoaddress(other, height - fork_height + 5, ADDRESS_BCRT1_UNSPENDABLE, sync_fun=self.no_op)
        other_tip = other.getbestblockhash()

        self.connect_nodes(0, 2)
        # Node 0 gets the whole competing chain and stays where it is.
        self.wait_until(lambda: any(item["hash"] == other_tip and item["status"] in ("valid-headers", "valid-fork")
                                    for item in node.getchaintips()), timeout=120)
        self.wait_until(lambda: len(self.info()["refill"]) > 0, timeout=60)
        assert_equal(node.getbestblockhash(), tip)
        with node.assert_debug_log(["Cannot switch to chain"]):
            node.submitblock(archive.getblock(self.info()["refill"][0]["hash"], 0))
        # Nothing was marked invalid.
        assert not any(item["status"] == "invalid" for item in node.getchaintips())

        refill = self.info()["refill"]
        assert len(refill) > 0
        assert_equal(node.getbestblockhash(), tip)
        for item in refill:
            node.submitblock(archive.getblock(item["hash"], 0))
        # With every block restored the node switches.
        self.wait_until(lambda: node.getbestblockhash() == other_tip, timeout=120)
        assert_equal(self.info()["refill"], [])
        assert_equal(node.gettxoutsetinfo()["bestblock"], other_tip)
        # The restored blocks are complete again, though no longer in the active chain.
        self.assert_complete()


if __name__ == '__main__':
    PQCStorageTest(__file__).main()
