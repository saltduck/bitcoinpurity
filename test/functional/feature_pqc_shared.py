#!/usr/bin/env python3
# Copyright (c) 2026 The Bitcoin Purity developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test shared ML-DSA-65 authorization of inputs with the same script.

The rules are specified in doc/purity-pqc-v4-shared-authorization.md. The
comments name the entries of that document's test plan. Signatures are made by
the pure-Python implementation in the test framework.
"""

from collections import namedtuple
import copy
import struct

from test_framework.blocktools import add_witness_commitment, create_block, create_coinbase
from test_framework.crypto import mldsa
from test_framework.messages import (
    COIN,
    COutPoint,
    CTransaction,
    CTxIn,
    CTxInWitness,
    CTxOut,
    ser_compact_size,
    sha256,
)
from test_framework.script import (
    CScript,
    OP_CHECKSIG,
    OP_DROP,
    OP_TRUE,
    SIGHASH_ALL,
    SIGHASH_ANYONECANPAY,
    SIGHASH_NONE,
    SIGHASH_SINGLE,
    SegwitV0SignatureHash,
)
from test_framework.script_util import script_to_p2sh_script, script_to_p2wsh_script
from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import assert_equal

PURITY_HEIGHT = 200
PQC_HEIGHT = 250
SHARED_HEIGHT = 260
FEE = 20_000
TAG = b"P2WSH/ML-DSA-65/group/v1"

MANDATORY = "mandatory-script-verify-flag-failed"
ERR_SHARED = f"{MANDATORY} (Invalid shared ML-DSA authorization)"
ERR_SIG = f"{MANDATORY} (Invalid ML-DSA signature)"
ERR_PUBKEY = f"{MANDATORY} (ML-DSA public key does not match its hash)"

PQKey = namedtuple("PQKey", "pk sk")
Coin = namedtuple("Coin", "outpoint value script script_pubkey")


def single_script(pq_pk):
    return CScript([sha256(pq_pk), OP_CHECKSIG])


def spent_outputs_hash(coins):
    return sha256(ser_compact_size(len(coins)) + b"".join(CTxOut(coin.value, coin.script_pubkey).serialize() for coin in coins))


class PQCSharedTest(BitcoinTestFramework):
    def set_test_params(self):
        self.num_nodes = 1
        self.setup_clean_chain = True
        self.base_args = [
            f"-testactivationheight=purity@{PURITY_HEIGHT}",
            f"-testactivationheight=rdtsgrandfatherfix@{PURITY_HEIGHT}",
            # The node's own relay policy instead of the test framework's -corepolicy default.
            "-corepolicy=0",
            "-blockprioritysize=0",
        ]
        self.extra_args = [self.base_args + [f"-testactivationheight=pqc@{PQC_HEIGHT}",
                                             f"-testactivationheight=pqcshared@{SHARED_HEIGHT}"]]

    def make_block(self, txs=()):
        node = self.nodes[0]
        tip = node.getbestblockhash()
        block = create_block(int(tip, 16), create_coinbase(node.getblockcount() + 1),
                             node.getblockheader(tip)["time"] + 1)
        block.vtx.extend(txs)
        add_witness_commitment(block)
        block.solve()
        return block

    def mine_to(self, height):
        while self.nodes[0].getblockcount() < height:
            assert_equal(self.nodes[0].submitblock(self.make_block().serialize().hex()), None)

    def accept_block(self, txs):
        node = self.nodes[0]
        height = node.getblockcount()
        assert_equal(node.submitblock(self.make_block(txs).serialize().hex()), None)
        assert_equal(node.getblockcount(), height + 1)

    def reject_block(self, txs, reason=None):
        """With no reason given, any script failure: block validation checks inputs in
        parallel and reports the failure of one of them."""
        node = self.nodes[0]
        tip = node.getbestblockhash()
        result = node.submitblock(self.make_block(txs).serialize().hex())
        if reason is None:
            assert result.startswith(MANDATORY), result
        else:
            assert_equal(result, reason)
        assert_equal(node.getbestblockhash(), tip)

    def fund(self, scripts):
        """Mine a block spending the next coinbase to the given witnessScripts, or
        (scriptPubKey, script) pairs. Returns a Coin for each."""
        node = self.nodes[0]
        coinbase = node.getblock(node.getblockhash(self.next_coinbase), 2)["tx"][0]
        self.next_coinbase += 1
        value = (50 * COIN - FEE) // len(scripts)
        tx = CTransaction()
        tx.vin = [CTxIn(COutPoint(int(coinbase["txid"], 16), 0))]
        outputs = [script if isinstance(script, tuple) else (script_to_p2wsh_script(script), script) for script in scripts]
        tx.vout = [CTxOut(value, script_pubkey) for script_pubkey, _ in outputs]
        self.accept_block([tx])
        txid = int(tx.rehash(), 16)
        return [Coin(COutPoint(txid, i), value, script, script_pubkey) for i, (script_pubkey, script) in enumerate(outputs)]

    def coins(self, layout):
        """One T1 coin per entry of layout, which gives the key index of each."""
        return self.fund([single_script(self.keys[k].pk) for k in layout])

    def spend(self, coins):
        self.output_count += 1
        tx = CTransaction()
        tx.vin = [CTxIn(coin.outpoint) for coin in coins]
        tx.vout = [CTxOut(sum(coin.value for coin in coins) - FEE, script_to_p2wsh_script(CScript([self.output_count, OP_DROP, OP_TRUE])))]
        tx.wit.vtxinwit = [CTxInWitness() for _ in coins]
        return tx

    def key_of(self, coin):
        return next(key for key in self.keys if single_script(key.pk) == coin.script)

    def group_sig(self, tx, index, coins, context=None):
        coin = coins[index]
        if context is None:
            context = TAG + spent_outputs_hash(coins) + struct.pack("<I", index)
        sighash = SegwitV0SignatureHash(coin.script, tx, index, SIGHASH_ALL, coin.value)
        return mldsa.sign(self.key_of(coin).sk, sighash, context) + bytes([SIGHASH_ALL])

    def sign_shared(self, tx, coins):
        """The first input of each script carries signature and key, the others the script."""
        seen = set()
        for i, coin in enumerate(coins):
            if coin.script in seen:
                tx.wit.vtxinwit[i].scriptWitness.stack = [coin.script]
            else:
                seen.add(coin.script)
                tx.wit.vtxinwit[i].scriptWitness.stack = [self.group_sig(tx, i, coins), self.key_of(coin).pk, coin.script]
        tx.rehash()
        return tx

    def sign_independent(self, tx, coins, hashtype=SIGHASH_ALL):
        for i, coin in enumerate(coins):
            sighash = SegwitV0SignatureHash(coin.script, tx, i, hashtype, coin.value)
            tx.wit.vtxinwit[i].scriptWitness.stack = [mldsa.sign(self.key_of(coin).sk, sighash) + bytes([hashtype]), self.key_of(coin).pk, coin.script]
        tx.rehash()
        return tx

    def shared(self, coins):
        return self.sign_shared(self.spend(coins), coins)

    def stack(self, tx, index):
        return tx.wit.vtxinwit[index].scriptWitness.stack

    def mempool_result(self, tx):
        return self.nodes[0].testmempoolaccept([tx.serialize().hex()])[0]

    def run_test(self):
        node = self.nodes[0]
        self.keys = [PQKey(*mldsa.keygen(bytes([i + 1]) * 32)) for i in range(3)]
        self.next_coinbase = 1
        self.output_count = 0

        self.mine_to(PURITY_HEIGHT - 2)
        self.log.info("Create outputs below the Purity activation height, exempt from the reduced-data rules")
        old = self.coins([0, 0])
        self.mine_to(PURITY_HEIGHT)
        boundary = self.coins([0, 0])
        mempool = self.coins([0, 0])
        valid = [self.coins(layout) for layout in ([0, 0], [0, 1, 0, 0, 1], [0, 1, 1], [1, 0, 0, 2])]
        many = self.coins([0] * 100)
        hashtypes = [self.coins([0, 0]) for _ in range(6)]
        invalid = {name: self.coins([0, 1, 0, 0, 1]) for name in (
            "no_primary", "primary_not_first", "second_primary", "extra_primary", "extra_secondary", "other_script",
            "pubkey", "other_sig", "hashtype", "empty_context", "index", "tag", "outputs_hash", "swapped")}
        ordinary = self.fund([single_script(self.keys[0].pk), single_script(self.keys[0].pk), CScript([OP_TRUE])])
        wrapped_script = single_script(self.keys[0].pk)
        wrapped = self.fund([wrapped_script, (script_to_p2sh_script(script_to_p2wsh_script(wrapped_script)), wrapped_script)])
        true_coin = self.fund([CScript([OP_TRUE])])
        stripped = self.coins([0, 0])
        copied = self.coins([0, 0])
        policy = self.coins([0, 1, 0, 0, 1])
        reorg = self.coins([0, 0])
        restart = self.coins([0, 0])
        assert node.getblockcount() < PQC_HEIGHT - 2

        self.log.info("A01: the activation heights")
        tx = self.shared(boundary)
        self.mine_to(PQC_HEIGHT - 1)
        self.reject_block([tx])
        self.mine_to(SHARED_HEIGHT - 2)
        # Ordinary ML-DSA-65 spends are valid here; the shared one is not, in a block or in the mempool.
        self.reject_block([tx])
        assert_equal(self.mempool_result(tx)["allowed"], False)
        self.mine_to(SHARED_HEIGHT - 1)
        mempool_tx = self.shared(mempool)
        assert_equal(self.mempool_result(mempool_tx)["allowed"], True)
        node.sendrawtransaction(mempool_tx.serialize().hex())
        self.accept_block([tx])
        assert_equal(node.getblockcount(), SHARED_HEIGHT)
        assert_equal(node.getrawmempool(), [mempool_tx.hash])
        self.accept_block([mempool_tx])
        assert_equal(node.getrawmempool(), [])

        self.log.info("Valid shared transactions: one group, interleaved groups, a group of one")
        for coins in valid + [old]:
            tx = self.shared(coins)
            groups = len({coin.script for coin in coins})
            assert_equal(tx.get_weight(), 4 * (10 + 43 + 41 * len(coins)) + 2 + 36 * len(coins) + 5268 * groups)
            self.accept_block([tx])
        tx = self.shared(many)
        assert_equal(tx.get_weight(), 25_482)  # 386 + 200N + 5268G less the 172 weight units of a second output
        self.accept_block([tx])

        self.log.info("A02: ordinary spends keep their rules")
        for coins, hashtype in zip(hashtypes, (SIGHASH_ALL, SIGHASH_NONE, SIGHASH_SINGLE, SIGHASH_ALL | SIGHASH_ANYONECANPAY,
                                               SIGHASH_NONE | SIGHASH_ANYONECANPAY, SIGHASH_SINGLE | SIGHASH_ANYONECANPAY)):
            self.accept_block([self.sign_independent(self.spend(coins), coins, hashtype)])
        tx = self.spend(true_coin)
        self.stack(tx, 0)[:] = [true_coin[0].script]
        self.accept_block([tx])
        # P2WSH nested in P2SH is no member of a group.
        tx = self.spend(wrapped)
        tx.vin[1].scriptSig = CScript([script_to_p2wsh_script(wrapped_script)])
        self.sign_shared(tx, wrapped)
        self.reject_block([tx])

        self.log.info("A03: structure of a shared transaction")
        # A script-only input together with an input that is not the single-signature script.
        tx = self.spend(ordinary)
        self.sign_shared(tx, ordinary[:2])
        self.stack(tx, 2)[:] = [ordinary[2].script]
        self.reject_block([tx], ERR_SHARED)

        def mutated(name, mutate):
            coins = invalid[name]
            tx = self.shared(coins)
            mutate(tx, coins)
            tx.rehash()
            return tx

        def swap_roles(tx, coins):
            self.stack(tx, 0)[:], self.stack(tx, 2)[:] = self.stack(tx, 2)[:], self.stack(tx, 0)[:]

        self.reject_block([mutated("no_primary", lambda tx, coins: self.stack(tx, 0).__setitem__(slice(None), [coins[0].script]))], ERR_SHARED)
        self.reject_block([mutated("primary_not_first", swap_roles)], ERR_SHARED)
        self.reject_block([mutated("second_primary", lambda tx, coins: self.stack(tx, 2).__setitem__(slice(None), self.stack(tx, 0)[:]))], ERR_SHARED)
        self.reject_block([mutated("extra_primary", lambda tx, coins: self.stack(tx, 0).insert(0, b""))], ERR_SHARED)
        self.reject_block([mutated("extra_secondary", lambda tx, coins: self.stack(tx, 2).insert(0, b""))], ERR_SHARED)
        self.reject_block([mutated("other_script", lambda tx, coins: self.stack(tx, 2).__setitem__(0, coins[1].script))], ERR_SHARED)
        self.reject_block([mutated("pubkey", lambda tx, coins: self.stack(tx, 0).__setitem__(1, self.keys[1].pk))], ERR_PUBKEY)
        self.reject_block([mutated("other_sig", lambda tx, coins: self.stack(tx, 0).__setitem__(0, self.stack(tx, 1)[0]))], ERR_SIG)

        self.log.info("A04: what the signature commits to")
        self.reject_block([mutated("hashtype", lambda tx, coins: self.stack(tx, 0).__setitem__(0, self.stack(tx, 0)[0][:-1] + b"\x81"))], ERR_SIG)
        contexts = {
            "empty_context": lambda coins: b"",
            "index": lambda coins: TAG + spent_outputs_hash(coins) + struct.pack("<I", 2),
            "tag": lambda coins: TAG.lower() + spent_outputs_hash(coins) + struct.pack("<I", 0),
            "outputs_hash": lambda coins: TAG + spent_outputs_hash(coins[:-1] + [coins[-1]._replace(value=1)]) + struct.pack("<I", 0),
        }
        for name, context in contexts.items():
            self.reject_block([mutated(name, lambda tx, coins: self.stack(tx, 0).__setitem__(0, self.group_sig(tx, 0, coins, context(coins))))], ERR_SIG)

        def swap_inputs(tx, coins):
            tx.vin[2], tx.vin[3] = tx.vin[3], tx.vin[2]

        self.reject_block([mutated("swapped", swap_inputs)], ERR_SIG)

        self.log.info("A07: the two kinds of signature cannot stand in for each other")
        original = self.sign_independent(self.spend(stripped), stripped)
        tx = copy.deepcopy(original)
        self.stack(tx, 1)[:] = [stripped[1].script]
        tx.rehash()
        assert_equal(tx.hash, original.hash)
        self.reject_block([tx], ERR_SIG)
        assert_equal(self.mempool_result(tx)["allowed"], False)
        # The original transaction, with the same txid, is unaffected.
        node.sendrawtransaction(original.serialize().hex())
        self.accept_block([original])
        tx = self.shared(copied)
        self.stack(tx, 1)[:] = self.stack(tx, 0)[:]
        self.reject_block([tx], ERR_SIG)

        self.log.info("Relay policy: a shared transaction is standard")
        tx = self.shared(policy)
        node.sendrawtransaction(tx.serialize().hex())
        assert_equal(node.getrawmempool(), [tx.hash])
        self.accept_block([tx])

        self.log.info("A06: reorganization below the shared authorization height")
        self.test_reorg(reorg)
        self.log.info("Restart, and startup options")
        self.test_restart(restart)

    def test_reorg(self, coins):
        node = self.nodes[0]
        height = node.getblockcount()
        # The shared transaction pays to a single-signature output, which an ordinary
        # ML-DSA-65 spend takes on: a descendant that is not a shared transaction itself.
        child_script = single_script(self.keys[2].pk)
        tx = self.spend(coins)
        tx.vout[0].scriptPubKey = script_to_p2wsh_script(child_script)
        self.sign_shared(tx, coins)
        node.sendrawtransaction(tx.serialize().hex())
        child_coins = [Coin(COutPoint(int(tx.hash, 16), 0), tx.vout[0].nValue, child_script, tx.vout[0].scriptPubKey)]
        child = self.spend(child_coins)
        # No relative lock time: cached lock points of an input that is still in the mempool
        # would get this transaction removed by any reorganization.
        child.vin[0].nSequence = 0xffffffff
        self.sign_independent(child, child_coins)
        node.sendrawtransaction(child.serialize().hex())
        assert_equal(set(node.getrawmempool()), {tx.hash, child.hash})

        # Next block at the shared height: both stay. Next block below it: both leave, although
        # ordinary ML-DSA-65 spends are still valid there.
        above, below = node.getblockhash(SHARED_HEIGHT + 1), node.getblockhash(SHARED_HEIGHT - 1)
        node.invalidateblock(above)
        assert_equal(node.getblockcount(), SHARED_HEIGHT)
        assert {tx.hash, child.hash} <= set(node.getrawmempool())
        node.invalidateblock(below)
        assert_equal(node.getblockcount(), SHARED_HEIGHT - 2)
        assert tx.hash not in node.getrawmempool()
        assert child.hash not in node.getrawmempool()
        assert_equal(self.mempool_result(tx)["allowed"], False)

        # Back above the height the transaction is judged again and accepted.
        node.reconsiderblock(below)
        node.reconsiderblock(above)
        assert_equal(node.getblockcount(), height)
        node.sendrawtransaction(tx.serialize().hex())
        self.accept_block([tx])

    def test_restart(self, coins):
        node = self.nodes[0]
        tip = node.getbestblockhash()
        self.restart_node(0, extra_args=self.extra_args[0] + ["-checkblocks=0", "-checklevel=4"])
        assert_equal(node.getbestblockhash(), tip)
        self.accept_block([self.shared(coins)])

        self.stop_node(0)
        node.assert_start_raises_init_error(
            self.base_args + [f"-testactivationheight=pqcshared@{SHARED_HEIGHT}"],
            "Error: -testactivationheight=pqcshared@height needs -testactivationheight=pqc@height at or below it.")
        node.assert_start_raises_init_error(
            self.base_args + [f"-testactivationheight=pqc@{SHARED_HEIGHT + 1}", f"-testactivationheight=pqcshared@{SHARED_HEIGHT}"],
            "Error: -testactivationheight=pqcshared@height needs -testactivationheight=pqc@height at or below it.")
        # Equal heights are allowed.
        self.start_node(0, extra_args=self.base_args + [f"-testactivationheight=pqc@{PQC_HEIGHT}", f"-testactivationheight=pqcshared@{PQC_HEIGHT}"])


if __name__ == '__main__':
    PQCSharedTest(__file__).main()
