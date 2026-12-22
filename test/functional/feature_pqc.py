#!/usr/bin/env python3
# Copyright (c) 2026 The Bitcoin Purity developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test ML-DSA-65 signature checks in native P2WSH scripts.

The rules are specified in doc/purity-pqc-consensus.md. This test covers the
activation boundary for blocks and the mempool, the consensus rules as seen by
block validation, the migration scripts, inputs exempt from the reduced-data
rules, relay policy, restart and reorganization below the activation height.
Signatures are made by the pure-Python implementation in the test framework,
independently of the node's verifier.
"""

from collections import namedtuple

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
    sha256,
)
from test_framework.script import (
    CScript,
    OP_0,
    OP_1,
    OP_1ADD,
    OP_2DROP,
    OP_2DUP,
    OP_CHECKMULTISIG,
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
    OP_SWAP,
    OP_TOALTSTACK,
    OP_TRUE,
    SIGHASH_ALL,
    SIGHASH_ANYONECANPAY,
    SIGHASH_SINGLE,
    SegwitV0SignatureHash,
    hash160,
)
from test_framework.script_util import (
    key_to_p2wpkh_script,
    keyhash_to_p2pkh_script,
    script_to_p2sh_script,
    script_to_p2wsh_script,
)
from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import assert_equal

PURITY_HEIGHT = 200
PQC_HEIGHT = 230
FEE = 20_000

ERR_PUSH_SIZE = "mandatory-script-verify-flag-failed (Push value size limit exceeded)"
ERR_SIG = "mandatory-script-verify-flag-failed (Invalid ML-DSA signature)"
ERR_COUNT = "mandatory-script-verify-flag-failed (Invalid number of ML-DSA signature checks)"
ERR_OBJECTS = "mandatory-script-verify-flag-failed (Oversized witness elements must be ML-DSA public keys and as many signatures)"
ERR_PUBKEY = "mandatory-script-verify-flag-failed (ML-DSA public key does not match its hash)"
ERR_COMMITMENT = "mandatory-script-verify-flag-failed (ML-DSA public key hash is not a literal of the script)"
ERR_DUPLICATE = "mandatory-script-verify-flag-failed (ML-DSA public key or signature used twice)"
ERR_MINIMALIF = "mandatory-script-verify-flag-failed (OP_IF/NOTIF argument must be minimal)"
ERR_FALSE = "mandatory-script-verify-flag-failed (Script evaluated without error but finished with a false/empty top stack element)"
ERR_DER = "mandatory-script-verify-flag-failed (Non-canonical DER signature)"

PQKey = namedtuple("PQKey", "pk sk")
Coin = namedtuple("Coin", "outpoint value script")


def single_script(pq_pk):
    return CScript([sha256(pq_pk), OP_CHECKSIG])


def dual_script(ec_pubkey, pq_pk):
    return CScript([OP_IF, OP_DUP, OP_HASH160, hash160(ec_pubkey), OP_EQUALVERIFY, OP_CHECKSIG,
                    OP_ELSE, sha256(pq_pk), OP_CHECKSIG, OP_ENDIF])


def multisig_script(pq_pks, m):
    """M of the given keys, counting the signers on the altstack."""
    ops = [OP_0, OP_TOALTSTACK]
    for pk in pq_pks:
        ops += [OP_IF, sha256(pk), OP_CHECKSIGVERIFY, OP_FROMALTSTACK, OP_1ADD, OP_TOALTSTACK, OP_ENDIF]
    return CScript(ops + [OP_FROMALTSTACK, m, OP_NUMEQUAL])


class PQCTest(BitcoinTestFramework):
    def set_test_params(self):
        self.num_nodes = 1
        self.setup_clean_chain = True
        self.extra_args = [[
            f"-testactivationheight=purity@{PURITY_HEIGHT}",
            f"-testactivationheight=rdtsgrandfatherfix@{PURITY_HEIGHT}",
            f"-testactivationheight=pqc@{PQC_HEIGHT}",
            # The node's own relay policy instead of the test framework's -corepolicy default.
            "-corepolicy=0",
            "-blockprioritysize=0",
        ]]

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

    def reject_block(self, txs, reason):
        node = self.nodes[0]
        tip = node.getbestblockhash()
        assert_equal(node.submitblock(self.make_block(txs).serialize().hex()), reason)
        assert_equal(node.getbestblockhash(), tip)

    def fund(self, **outputs):
        """Mine a block spending the next coinbase to the given outputs. Each value is a
        witnessScript, or a (scriptPubKey, script) pair. Returns a Coin per name."""
        node = self.nodes[0]
        coinbase = node.getblock(node.getblockhash(self.next_coinbase), 2)["tx"][0]
        self.next_coinbase += 1
        value = (50 * COIN - FEE) // len(outputs)
        tx = CTransaction()
        tx.vin = [CTxIn(COutPoint(int(coinbase["txid"], 16), 0))]
        scripts = []
        for output in outputs.values():
            script_pubkey, script = output if isinstance(output, tuple) else (script_to_p2wsh_script(output), output)
            tx.vout.append(CTxOut(value, script_pubkey))
            scripts.append(script)
        self.accept_block([tx])
        txid = int(tx.rehash(), 16)
        return {name: Coin(COutPoint(txid, i), value, script) for i, (name, script) in enumerate(zip(outputs, scripts))}

    def spend(self, coins, script_pubkey=None):
        """An unsigned transaction spending the coins to one output, by default a fresh
        anyone-can-spend P2WSH script."""
        if script_pubkey is None:
            self.output_count += 1
            script_pubkey = script_to_p2wsh_script(CScript([self.output_count, OP_DROP, OP_TRUE]))
        tx = CTransaction()
        tx.vin = [CTxIn(coin.outpoint) for coin in coins]
        tx.vout = [CTxOut(sum(coin.value for coin in coins) - FEE, script_pubkey)]
        tx.wit.vtxinwit = [CTxInWitness() for _ in coins]
        return tx

    def pq_sig(self, tx, index, coin, key, hashtype=SIGHASH_ALL):
        sighash = SegwitV0SignatureHash(coin.script, tx, index, hashtype, coin.value)
        return mldsa.sign(key.sk, sighash) + bytes([hashtype])

    def ec_sig(self, tx, index, coin, script_code=None):
        sighash = SegwitV0SignatureHash(script_code or coin.script, tx, index, SIGHASH_ALL, coin.value)
        return self.ec.sign_ecdsa(sighash) + bytes([SIGHASH_ALL])

    def sign_multisig(self, tx, index, coin, keys, signers, selector=b"\x01"):
        """Witness for multisig_script: from the last key to the first, a signer gives
        signature, key and selector, the others an empty element."""
        stack = []
        for i in reversed(range(len(keys))):
            stack += [self.pq_sig(tx, index, coin, keys[i]), keys[i].pk, selector] if i in signers else [b""]
        tx.wit.vtxinwit[index].scriptWitness.stack = stack + [coin.script]

    def sign_pq(self, tx, index, coin, key=None, *, extra=(), hashtype=SIGHASH_ALL):
        """Witness for a script ending in an ML-DSA-65 check: signature, key, extra elements, script."""
        key = key or self.pq
        tx.wit.vtxinwit[index].scriptWitness.stack = [self.pq_sig(tx, index, coin, key, hashtype), key.pk, *extra, coin.script]

    def sign_ec_branch(self, tx, index, coin):
        tx.wit.vtxinwit[index].scriptWitness.stack = [self.ec_sig(tx, index, coin), self.ec_pubkey, b"\x01", coin.script]

    def spend_pq(self, coin, *, extra=()):
        tx = self.spend([coin])
        self.sign_pq(tx, 0, coin, extra=extra)
        tx.rehash()
        return tx

    def assert_mempool_accepts(self, tx):
        assert_equal(self.nodes[0].testmempoolaccept([tx.serialize().hex()])[0]["allowed"], True)

    def assert_mempool_rejects(self, tx, reason):
        result = self.nodes[0].testmempoolaccept([tx.serialize().hex()])[0]
        assert_equal(result["allowed"], False)
        assert_equal(result["reject-reason"], reason)

    def has_pq_witness(self, txid):
        tx = self.nodes[0].getrawtransaction(txid, True)
        return any(len(item) // 2 in (mldsa.PUBKEY_SIZE, mldsa.SIGNATURE_SIZE + 1)
                   for vin in tx["vin"] for item in vin.get("txinwitness", []))

    def run_test(self):
        node = self.nodes[0]
        self.keys = [PQKey(*mldsa.keygen(bytes([i + 1]) * 32)) for i in range(20)]
        self.pq = self.keys[0]
        self.ec = ECKey()
        self.ec.generate()
        self.ec_pubkey = self.ec.get_pubkey().get_bytes()
        self.next_coinbase = 1
        self.output_count = 0
        pq_hash = sha256(self.pq.pk)
        single = single_script(self.pq.pk)
        dual = dual_script(self.ec_pubkey, self.pq.pk)
        assert_equal((len(single), len(dual)), (34, 62))
        drop_single = CScript([OP_DROP, pq_hash, OP_CHECKSIG])
        unused = CScript([OP_2DROP, OP_1])
        twice = CScript([OP_2DUP, pq_hash, OP_CHECKSIGVERIFY, pq_hash, OP_CHECKSIG])
        drop_pair = CScript([OP_2DROP, pq_hash, OP_CHECKSIG])
        from_witness = CScript([OP_CHECKSIG])
        checkmultisig = CScript([OP_1, OP_SWAP, OP_1, OP_CHECKMULTISIG])
        two_of_three = multisig_script([key.pk for key in self.keys[:3]], 2)
        assert_equal(len(two_of_three), 122)
        twenty = multisig_script([key.pk for key in self.keys], 20)
        same_twice = multisig_script([self.keys[0].pk, self.keys[0].pk, self.keys[1].pk], 2)
        # Drops 25 witness elements before the check.
        bulky = CScript([OP_2DROP] * 12 + [OP_DROP, pq_hash, OP_CHECKSIG])

        self.mine_to(PURITY_HEIGHT - 2)
        self.log.info("Create outputs below the Purity activation height, exempt from the reduced-data rules")
        old = self.fund(single=single, single2=single, drop=drop_single)
        assert_equal(node.getblockcount(), PURITY_HEIGHT - 1)
        self.mine_to(PURITY_HEIGHT)
        self.log.info("Create outputs above it")
        a = self.fund(boundary=single, ec=(key_to_p2wpkh_script(self.ec_pubkey), None),
                      single=single, dual_pq=dual, dual_ec=dual, mix_single=single, mix_dual=dual, hashtype=single,
                      multisig=two_of_three, twenty=twenty)
        b = self.fund(bad=single, other_key=single, unused=unused, twice=twice, drop_pair=drop_pair, objects=drop_single,
                      from_witness=from_witness, wrapped=(script_to_p2sh_script(script_to_p2wsh_script(single)), single),
                      checkmultisig=checkmultisig, drop=drop_single, few=two_of_three, selector=two_of_three,
                      duplicate=same_twice)
        c = self.fund(item80=drop_single, item81=drop_single, bulky=bulky, limit_dual=dual, limit_single=single,
                      multisig=two_of_three, restart=single, reorg=single)

        self.test_before_activation(a)
        self.test_activation_boundary(a)
        self.test_valid_spends(a, old)
        self.test_invalid_spends(b)
        self.test_migration()
        self.test_policy(c)
        self.test_restart(c)
        self.test_reorg(c)

    def test_before_activation(self, a):
        node = self.nodes[0]
        self.mine_to(PQC_HEIGHT - 2)
        self.log.info("Two blocks before activation the mempool and blocks reject an ML-DSA-65 spend")
        self.boundary_tx = self.spend_pq(a["boundary"])
        self.assert_mempool_rejects(self.boundary_tx, "bad-witness-witness-size")
        self.reject_block([self.boundary_tx], ERR_PUSH_SIZE)

        self.log.info("Moving coins to a dual-path output needs no new rule")
        dual = dual_script(self.ec_pubkey, self.pq.pk)
        step1 = self.spend([a["ec"]], script_to_p2wsh_script(dual))
        script_code = keyhash_to_p2pkh_script(hash160(self.ec_pubkey))
        step1.wit.vtxinwit[0].scriptWitness.stack = [self.ec_sig(step1, 0, a["ec"], script_code), self.ec_pubkey]
        step1.rehash()
        self.assert_mempool_accepts(step1)
        self.accept_block([step1])
        self.migrating = Coin(COutPoint(int(step1.hash, 16), 0), step1.vout[0].nValue, dual)
        assert_equal(node.getblockcount(), PQC_HEIGHT - 1)

    def test_activation_boundary(self, a):
        node = self.nodes[0]
        self.log.info("One block before activation the mempool accepts it, because the next block can include it")
        self.assert_mempool_accepts(self.boundary_tx)
        txid = node.sendrawtransaction(self.boundary_tx.serialize().hex())
        block_hash = self.generate(node, 1)[0]
        assert_equal(node.getblockcount(), PQC_HEIGHT)
        assert txid in node.getblock(block_hash)["tx"]

    def test_valid_spends(self, a, old):
        self.log.info("Valid ML-DSA-65 spends")
        self.accept_block([self.spend_pq(a["single"])])

        tx = self.spend([a["dual_pq"]])
        self.sign_pq(tx, 0, a["dual_pq"], extra=[b""])
        self.accept_block([tx])

        tx = self.spend([a["dual_ec"]])
        self.sign_ec_branch(tx, 0, a["dual_ec"])
        self.accept_block([tx])

        self.log.info("Multisignature: 2-of-3 and 20-of-20")
        tx = self.spend([a["multisig"]])
        self.sign_multisig(tx, 0, a["multisig"], self.keys[:3], {0, 2})
        self.accept_block([tx])
        tx = self.spend([a["twenty"]])
        self.sign_multisig(tx, 0, a["twenty"], self.keys, set(range(20)))
        self.accept_block([tx])

        self.log.info("Every hash type is available")
        tx = self.spend([a["hashtype"]])
        self.sign_pq(tx, 0, a["hashtype"], hashtype=SIGHASH_SINGLE | SIGHASH_ANYONECANPAY)
        self.accept_block([tx])

        self.log.info("An output exempt from the reduced-data rules can use ML-DSA-65 and keeps its 520-byte limit")
        self.accept_block([self.spend_pq(old["single"])])
        self.accept_block([self.spend_pq(old["drop"], extra=[bytes(400)])])

        self.log.info("Exempt, ML-DSA-65 and ECDSA inputs in one transaction")
        coins = [old["single2"], a["mix_single"], a["mix_dual"]]
        tx = self.spend(coins)
        self.sign_pq(tx, 0, coins[0])
        self.sign_pq(tx, 1, coins[1])
        self.sign_ec_branch(tx, 2, coins[2])
        self.accept_block([tx])

    def test_invalid_spends(self, b):
        self.log.info("Invalid signatures")
        tx = self.spend_pq(b["bad"])
        stack = tx.wit.vtxinwit[0].scriptWitness.stack
        good_sig = stack[0]
        stack[0] = good_sig[:1000] + bytes([good_sig[1000] ^ 1]) + good_sig[1001:]
        self.reject_block([tx], ERR_SIG)
        tx = self.spend([b["bad"]])
        self.sign_pq(tx, 0, b["bad"], hashtype=0x04)
        self.reject_block([tx], ERR_SIG)

        self.log.info("The key has to match the hash, and the hash has to be a literal of the script")
        tx = self.spend([b["other_key"]])
        self.sign_pq(tx, 0, b["other_key"], self.keys[1])
        self.reject_block([tx], ERR_PUBKEY)
        tx = self.spend([b["from_witness"]])
        self.sign_pq(tx, 0, b["from_witness"], extra=[sha256(self.pq.pk)])
        self.reject_block([tx], ERR_COMMITMENT)

        self.log.info("Every pair must be checked exactly once")
        tx = self.spend([b["unused"]])
        self.sign_pq(tx, 0, b["unused"])
        self.reject_block([tx], ERR_COUNT)
        tx = self.spend([b["twice"]])
        self.sign_pq(tx, 0, b["twice"])
        self.reject_block([tx], ERR_COUNT)

        self.log.info("Junk of the exempt lengths is rejected")
        tx = self.spend([b["drop_pair"]])
        self.sign_pq(tx, 0, b["drop_pair"], extra=[bytes(mldsa.SIGNATURE_SIZE + 1), bytes(mldsa.PUBKEY_SIZE)])
        self.reject_block([tx], ERR_COUNT)
        tx = self.spend([b["objects"]])
        self.sign_pq(tx, 0, b["objects"], extra=[bytes(mldsa.PUBKEY_SIZE)])
        self.reject_block([tx], ERR_OBJECTS)

        self.log.info("Multisignature: too few signers, a non-minimal selector, one key counted twice")
        tx = self.spend([b["few"]])
        self.sign_multisig(tx, 0, b["few"], self.keys[:3], {1})
        self.reject_block([tx], ERR_FALSE)
        tx = self.spend([b["selector"]])
        self.sign_multisig(tx, 0, b["selector"], self.keys[:3], {0, 2}, selector=b"\x02")
        self.reject_block([tx], ERR_MINIMALIF)
        tx = self.spend([b["duplicate"]])
        self.sign_multisig(tx, 0, b["duplicate"], [self.keys[0], self.keys[0], self.keys[1]], {0, 1})
        self.reject_block([tx], ERR_DUPLICATE)

        self.log.info("Above the Purity height a 400-byte element is too large")
        self.reject_block([self.spend_pq(b["drop"], extra=[bytes(400)])], ERR_PUSH_SIZE)

        self.log.info("P2WSH nested in P2SH and OP_CHECKMULTISIG are unchanged")
        tx = self.spend_pq(b["wrapped"])
        tx.vin[0].scriptSig = CScript([script_to_p2wsh_script(b["wrapped"].script)])
        tx.rehash()
        self.reject_block([tx], ERR_PUSH_SIZE)
        tx = self.spend([b["checkmultisig"]])
        coin = b["checkmultisig"]
        tx.wit.vtxinwit[0].scriptWitness.stack = [b"", self.pq_sig(tx, 0, coin, self.pq), self.pq.pk, coin.script]
        self.reject_block([tx], ERR_DER)

    def test_migration(self):
        node = self.nodes[0]
        self.log.info("Second migration step: spend the ML-DSA branch of the dual-path output to an ML-DSA-only output")
        key2 = self.keys[1]
        single2 = single_script(key2.pk)
        step2 = self.spend([self.migrating], script_to_p2wsh_script(single2))
        self.sign_pq(step2, 0, self.migrating, extra=[b""])
        step2.rehash()
        txid2 = node.sendrawtransaction(step2.serialize().hex())
        final = Coin(COutPoint(int(step2.hash, 16), 0), step2.vout[0].nValue, single2)
        step3 = self.spend([final])
        self.sign_pq(step3, 0, final, key2)
        txid3 = node.sendrawtransaction(step3.serialize().hex())
        block = node.getblock(self.generate(node, 1)[0])
        assert txid2 in block["tx"] and txid3 in block["tx"]

    def test_policy(self, c):
        self.log.info("A multisignature spend is standard: every pair is deducted")
        tx = self.spend([c["multisig"]])
        self.sign_multisig(tx, 0, c["multisig"], self.keys[:3], {1, 2})
        self.assert_mempool_accepts(tx)

        self.log.info("Elements next to the pair keep the ordinary relay limits")
        self.assert_mempool_accepts(self.spend_pq(c["item80"], extra=[bytes(80)]))
        self.assert_mempool_rejects(self.spend_pq(c["item81"], extra=[bytes(81)]), "bad-witness-stackitem-size")
        bulky = self.spend_pq(c["bulky"], extra=[bytes(80)] * 25)
        self.assert_mempool_rejects(bulky, "bad-witness-witness-size")
        self.log.info("These are relay limits only")
        self.accept_block([bulky])

        self.log.info("-maxscriptsize limits what is left after deducting the pair: 65 bytes dual-path, 36 bytes single")
        dual_tx = self.spend([c["limit_dual"]])
        self.sign_pq(dual_tx, 0, c["limit_dual"], extra=[b""])
        single_tx = self.spend_pq(c["limit_single"])
        self.assert_mempool_accepts(dual_tx)
        self.restart_node(0, extra_args=self.extra_args[0] + ["-maxscriptsize=64"])
        self.assert_mempool_rejects(dual_tx, "bad-witness-witness-size")
        self.assert_mempool_accepts(single_tx)
        self.restart_node(0, extra_args=self.extra_args[0] + ["-maxscriptsize=65"])
        self.assert_mempool_accepts(dual_tx)
        self.restart_node(0)

    def test_restart(self, c):
        node = self.nodes[0]
        self.log.info("An ML-DSA-65 spend in the mempool survives a restart")
        self.restart_tx = self.spend_pq(c["restart"])
        txid = node.sendrawtransaction(self.restart_tx.serialize().hex())
        self.restart_node(0)
        self.wait_until(lambda: node.getmempoolinfo()["loaded"])
        assert txid in node.getrawmempool()

    def test_reorg(self, c):
        node = self.nodes[0]
        reorg_tx = self.spend_pq(c["reorg"])
        txid = node.sendrawtransaction(reorg_tx.serialize().hex())
        assert_equal(len(node.getrawmempool()), 2)

        self.log.info("After a reorganization to two blocks below activation the mempool holds no ML-DSA-65 spend")
        node.invalidateblock(node.getblockhash(PQC_HEIGHT - 1))
        assert_equal(node.getblockcount(), PQC_HEIGHT - 2)
        mempool = node.getrawmempool()
        assert txid not in mempool
        assert not any(self.has_pq_witness(entry) for entry in mempool)
        self.assert_mempool_rejects(reorg_tx, "bad-witness-witness-size")

        self.log.info("Block templates stay valid, and the spend is accepted again one block before activation")
        self.generate(node, 1)
        assert_equal(node.getblockcount(), PQC_HEIGHT - 1)
        assert_equal(node.sendrawtransaction(reorg_tx.serialize().hex()), txid)
        block = node.getblock(self.generate(node, 1)[0])
        assert_equal(block["height"], PQC_HEIGHT)
        assert txid in block["tx"]


if __name__ == "__main__":
    PQCTest(__file__).main()
