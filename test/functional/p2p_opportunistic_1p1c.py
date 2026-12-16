#!/usr/bin/env python3
# Copyright (c) 2024-present The Bitcoin Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""
Test opportunistic 1p1c package submission logic.
"""

from decimal import Decimal
import time

from test_framework.blocktools import MAX_STANDARD_TX_WEIGHT
from test_framework.mempool_util import (
    DEFAULT_MIN_RELAY_TX_FEE,
    fill_mempool,
)
from test_framework.messages import (
    CInv,
    COIN,
    CTxInWitness,
    MAX_BIP125_RBF_SEQUENCE,
    MSG_WTX,
    msg_inv,
    msg_tx,
    tx_from_hex,
)
from test_framework.p2p import (
    NONPREF_PEER_TX_DELAY,
    P2PInterface,
    TXID_RELAY_DELAY,
)
from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import (
    assert_equal,
    assert_greater_than,
    assert_greater_than_or_equal,
)
from test_framework.wallet import (
    MiniWallet,
    MiniWalletMode,
)

# 1sat/vB feerate denominated in BTC/KvB
FEERATE_1SAT_VB = Decimal("0.00001000")
# Number of seconds to wait to ensure no getdata is received
GETDATA_WAIT = 60
TRUC_MAX_VSIZE = 10000

def cleanup(func):
    def wrapper(self, *args, **kwargs):
        try:
            func(self, *args, **kwargs)
        finally:
            self.nodes[0].disconnect_p2ps()
            # Do not clear the node's mempool, as each test requires mempool min feerate > min
            # relay feerate. However, do check that this is the case.
            assert self.nodes[0].getmempoolinfo()["mempoolminfee"] > self.nodes[0].getnetworkinfo()["relayfee"]
            # Ensure we do not try to spend the same UTXOs in subsequent tests, as they will look like RBF attempts.
            self.wallet.rescan_utxos(include_mempool=True)

            # Resets if mocktime was used
            self.nodes[0].setmocktime(0)
    return wrapper

class PackageRelayTest(BitcoinTestFramework):
    def set_test_params(self):
        self.setup_clean_chain = True
        self.num_nodes = 1
        self.extra_args = [[
            "-datacarriersize=100000",
            "-maxmempool=5",
            "-mempooltruc=enforce",
        ]]
        self.supports_cli = False

    def create_tx_below_mempoolminfee(self, wallet):
        """Create a 1-input 0.1sat/vB transaction using a confirmed UTXO. Decrement and use
        self.sequence so that subsequent calls to this function result in unique transactions."""

        self.sequence -= 1
        assert_greater_than(self.nodes[0].getmempoolinfo()["mempoolminfee"], Decimal(DEFAULT_MIN_RELAY_TX_FEE) / COIN)

        return wallet.create_self_transfer(fee_rate=Decimal(DEFAULT_MIN_RELAY_TX_FEE) / COIN, sequence=self.sequence, confirmed_only=True)

    @cleanup
    def test_basic_child_then_parent(self):
        node = self.nodes[0]
        self.log.info("Check that opportunistic 1p1c logic works when child is received before parent")

        low_fee_parent = self.create_tx_below_mempoolminfee(self.wallet)
        high_fee_child = self.wallet.create_self_transfer(utxo_to_spend=low_fee_parent["new_utxo"], fee_rate=20*FEERATE_1SAT_VB)

        peer_sender = node.add_p2p_connection(P2PInterface())

        # 1. Child is received first (perhaps the low feerate parent didn't meet feefilter or the requests were sent to different nodes). It is missing an input.
        high_child_wtxid_int = int(high_fee_child["tx"].getwtxid(), 16)
        peer_sender.send_and_ping(msg_inv([CInv(t=MSG_WTX, h=high_child_wtxid_int)]))
        peer_sender.wait_for_getdata([high_child_wtxid_int])
        peer_sender.send_and_ping(msg_tx(high_fee_child["tx"]))

        # 2. Node requests the missing parent by txid.
        parent_txid_int = int(low_fee_parent["txid"], 16)
        peer_sender.wait_for_getdata([parent_txid_int])

        # 3. Sender relays the parent. Parent+Child are evaluated as a package and accepted.
        peer_sender.send_and_ping(msg_tx(low_fee_parent["tx"]))

        # 4. Both transactions should now be in mempool.
        node_mempool = node.getrawmempool()
        assert low_fee_parent["txid"] in node_mempool
        assert high_fee_child["txid"] in node_mempool

        node.disconnect_p2ps()

    @cleanup
    def test_basic_parent_then_child(self, wallet):
        node = self.nodes[0]
        low_fee_parent = self.create_tx_below_mempoolminfee(wallet)
        high_fee_child = wallet.create_self_transfer(utxo_to_spend=low_fee_parent["new_utxo"], fee_rate=20*FEERATE_1SAT_VB)

        peer_sender = node.add_outbound_p2p_connection(P2PInterface(), p2p_idx=1, connection_type="outbound-full-relay")
        peer_ignored = node.add_outbound_p2p_connection(P2PInterface(), p2p_idx=2, connection_type="outbound-full-relay")

        # 1. Parent is relayed first. It is too low feerate.
        parent_wtxid_int = int(low_fee_parent["tx"].getwtxid(), 16)
        peer_sender.send_and_ping(msg_inv([CInv(t=MSG_WTX, h=parent_wtxid_int)]))
        peer_sender.wait_for_getdata([parent_wtxid_int])
        peer_sender.send_and_ping(msg_tx(low_fee_parent["tx"]))
        assert low_fee_parent["txid"] not in node.getrawmempool()

        # Send again from peer_ignored, check that it is ignored
        peer_ignored.send_and_ping(msg_inv([CInv(t=MSG_WTX, h=parent_wtxid_int)]))
        assert "getdata" not in peer_ignored.last_message

        # 2. Child is relayed next. It is missing an input.
        high_child_wtxid_int = int(high_fee_child["tx"].getwtxid(), 16)
        peer_sender.send_and_ping(msg_inv([CInv(t=MSG_WTX, h=high_child_wtxid_int)]))
        peer_sender.wait_for_getdata([high_child_wtxid_int])
        peer_sender.send_and_ping(msg_tx(high_fee_child["tx"]))

        # 3. Node requests the missing parent by txid.
        # It should do so even if it has previously rejected that parent for being too low feerate.
        parent_txid_int = int(low_fee_parent["txid"], 16)
        peer_sender.wait_for_getdata([parent_txid_int])

        # 4. Sender re-relays the parent. Parent+Child are evaluated as a package and accepted.
        peer_sender.send_and_ping(msg_tx(low_fee_parent["tx"]))

        # 5. Both transactions should now be in mempool.
        node_mempool = node.getrawmempool()
        assert low_fee_parent["txid"] in node_mempool
        assert high_fee_child["txid"] in node_mempool

    @cleanup
    def test_low_and_high_child(self, wallet):
        node = self.nodes[0]
        low_fee_parent = self.create_tx_below_mempoolminfee(wallet)
        # This feerate is above mempoolminfee, but not enough to also bump the low feerate parent.
        feerate_just_above = node.getmempoolinfo()["mempoolminfee"]
        med_fee_child = wallet.create_self_transfer(utxo_to_spend=low_fee_parent["new_utxo"], fee_rate=feerate_just_above)
        high_fee_child = wallet.create_self_transfer(utxo_to_spend=low_fee_parent["new_utxo"], fee_rate=999*FEERATE_1SAT_VB)

        peer_sender = node.add_outbound_p2p_connection(P2PInterface(), p2p_idx=1, connection_type="outbound-full-relay")
        peer_ignored = node.add_outbound_p2p_connection(P2PInterface(), p2p_idx=2, connection_type="outbound-full-relay")

        self.log.info("Check that tx caches low fee parent + low fee child package rejections")

        # 1. Send parent, rejected for being low feerate.
        parent_wtxid_int = int(low_fee_parent["tx"].getwtxid(), 16)
        peer_sender.send_and_ping(msg_inv([CInv(t=MSG_WTX, h=parent_wtxid_int)]))
        peer_sender.wait_for_getdata([parent_wtxid_int])
        peer_sender.send_and_ping(msg_tx(low_fee_parent["tx"]))
        assert low_fee_parent["txid"] not in node.getrawmempool()

        # Send again from peer_ignored, check that it is ignored
        peer_ignored.send_and_ping(msg_inv([CInv(t=MSG_WTX, h=parent_wtxid_int)]))
        assert "getdata" not in peer_ignored.last_message

        # 2. Send an (orphan) child that has a higher feerate, but not enough to bump the parent.
        med_child_wtxid_int = int(med_fee_child["tx"].getwtxid(), 16)
        peer_sender.send_and_ping(msg_inv([CInv(t=MSG_WTX, h=med_child_wtxid_int)]))
        peer_sender.wait_for_getdata([med_child_wtxid_int])
        peer_sender.send_and_ping(msg_tx(med_fee_child["tx"]))

        # 3. Node requests the orphan's missing parent.
        parent_txid_int = int(low_fee_parent["txid"], 16)
        peer_sender.wait_for_getdata([parent_txid_int])

        # 4. The low parent + low child are submitted as a package. They are not accepted due to low package feerate.
        peer_sender.send_and_ping(msg_tx(low_fee_parent["tx"]))

        assert low_fee_parent["txid"] not in node.getrawmempool()
        assert med_fee_child["txid"] not in node.getrawmempool()

        # If peer_ignored announces the low feerate child, it should be ignored
        peer_ignored.send_and_ping(msg_inv([CInv(t=MSG_WTX, h=med_child_wtxid_int)]))
        assert "getdata" not in peer_ignored.last_message
        # If either peer sends the parent again, package evaluation should not be attempted
        peer_sender.send_and_ping(msg_tx(low_fee_parent["tx"]))
        peer_ignored.send_and_ping(msg_tx(low_fee_parent["tx"]))

        assert low_fee_parent["txid"] not in node.getrawmempool()
        assert med_fee_child["txid"] not in node.getrawmempool()

        # 5. Send the high feerate (orphan) child
        high_child_wtxid_int = int(high_fee_child["tx"].getwtxid(), 16)
        peer_sender.send_and_ping(msg_inv([CInv(t=MSG_WTX, h=high_child_wtxid_int)]))
        peer_sender.wait_for_getdata([high_child_wtxid_int])
        peer_sender.send_and_ping(msg_tx(high_fee_child["tx"]))

        # 6. Node requests the orphan's parent, even though it has already been rejected, both by
        # itself and with a child. This is necessary, otherwise high_fee_child can be censored.
        parent_txid_int = int(low_fee_parent["txid"], 16)
        peer_sender.wait_for_getdata([parent_txid_int])

        # 7. The low feerate parent + high feerate child are submitted as a package.
        peer_sender.send_and_ping(msg_tx(low_fee_parent["tx"]))

        # 8. Both transactions should now be in mempool
        node_mempool = node.getrawmempool()
        assert low_fee_parent["txid"] in node_mempool
        assert high_fee_child["txid"] in node_mempool
        assert med_fee_child["txid"] not in node_mempool

    @cleanup
    def test_trimmed_package(self):
        self.log.info("Check that a 1p1c package evicted right after submission can be bumped by another child")
        node = self.nodes[0]
        node.setmocktime(int(time.time()))
        mempoolmin_feerate = node.getmempoolinfo()["mempoolminfee"]
        worst_feerate_btcvb = min(entry["fees"]["descendant"] / entry["descendantsize"] for entry in node.getrawmempool(verbose=True).values())
        # Large enough to trigger eviction
        target_vsize_each = 50000
        assert_greater_than(target_vsize_each * 2, node.getmempoolinfo()["maxmempool"] - node.getmempoolinfo()["usage"])
        # The parent alone is below mempoolminfee. The pair clears it but has the
        # lowest descendant feerate once submitted, so both are evicted immediately.
        low_fee_parent = self.wallet.create_self_transfer(fee_rate=mempoolmin_feerate - Decimal("0.0000001"), target_vsize=target_vsize_each, confirmed_only=True)
        low_fee_child = self.wallet.create_self_transfer(utxo_to_spend=low_fee_parent["new_utxo"], fee_rate=worst_feerate_btcvb * 1000 - Decimal("0.0000001"), target_vsize=target_vsize_each)
        package_feerate_btcvb = (low_fee_parent["fee"] + low_fee_child["fee"]) / (low_fee_parent["tx"].get_vsize() + low_fee_child["tx"].get_vsize())
        assert_greater_than(worst_feerate_btcvb, package_feerate_btcvb)
        assert_greater_than(package_feerate_btcvb, mempoolmin_feerate / 1000)
        high_fee_child = self.wallet.create_self_transfer(utxo_to_spend=low_fee_parent["new_utxo"], fee=Decimal("0.01"))

        peer_sender = node.add_outbound_p2p_connection(P2PInterface(), p2p_idx=1, connection_type="outbound-full-relay")

        # 1. Send parent, rejected for being low feerate.
        parent_wtxid_int = int(low_fee_parent["tx"].getwtxid(), 16)
        peer_sender.send_and_ping(msg_inv([CInv(t=MSG_WTX, h=parent_wtxid_int)]))
        peer_sender.wait_for_getdata([parent_wtxid_int])
        peer_sender.send_and_ping(msg_tx(low_fee_parent["tx"]))
        assert low_fee_parent["txid"] not in node.getrawmempool()

        # 2. Send the (orphan) child.
        low_child_wtxid_int = int(low_fee_child["tx"].getwtxid(), 16)
        peer_sender.send_and_ping(msg_inv([CInv(t=MSG_WTX, h=low_child_wtxid_int)]))
        peer_sender.wait_for_getdata([low_child_wtxid_int])
        peer_sender.send_and_ping(msg_tx(low_fee_child["tx"]))

        # 3. The parent + child are submitted as a package, accepted, and then evicted.
        parent_txid_int = int(low_fee_parent["txid"], 16)
        node.bumpmocktime(TXID_RELAY_DELAY)
        peer_sender.wait_for_getdata([parent_txid_int])
        peer_sender.send_and_ping(msg_tx(low_fee_parent["tx"]))
        assert low_fee_parent["txid"] not in node.getrawmempool()
        assert low_fee_child["txid"] not in node.getrawmempool()
        assert_greater_than(node.getmempoolinfo()["mempoolminfee"], package_feerate_btcvb * 1000)

        # 4. Send a high feerate (orphan) child. The parent is requested and reconsidered with it.
        high_child_wtxid_int = int(high_fee_child["tx"].getwtxid(), 16)
        peer_sender.send_and_ping(msg_inv([CInv(t=MSG_WTX, h=high_child_wtxid_int)]))
        peer_sender.wait_for_getdata([high_child_wtxid_int])
        peer_sender.send_and_ping(msg_tx(high_fee_child["tx"]))
        node.bumpmocktime(TXID_RELAY_DELAY)
        peer_sender.wait_for_getdata([parent_txid_int])
        peer_sender.send_and_ping(msg_tx(low_fee_parent["tx"]))

        node_mempool = node.getrawmempool()
        assert low_fee_parent["txid"] in node_mempool
        assert high_fee_child["txid"] in node_mempool

    @cleanup
    def test_orphan_consensus_failure(self):
        self.log.info("Check opportunistic 1p1c logic requires parent and child to be from the same peer")
        node = self.nodes[0]
        low_fee_parent = self.create_tx_below_mempoolminfee(self.wallet)
        coin = low_fee_parent["new_utxo"]
        address = node.get_deterministic_priv_key().address
        # Create raw transaction spending the parent, but with no signature (a consensus error).
        hex_orphan_no_sig = node.createrawtransaction([{"txid": coin["txid"], "vout": coin["vout"]}], {address : coin["value"] - Decimal("0.0001")})
        tx_orphan_bad_wit = tx_from_hex(hex_orphan_no_sig)
        tx_orphan_bad_wit.wit.vtxinwit.append(CTxInWitness())
        tx_orphan_bad_wit.wit.vtxinwit[0].scriptWitness.stack = [b'garbage']

        bad_orphan_sender = node.add_outbound_p2p_connection(P2PInterface(), p2p_idx=0)
        parent_sender = node.add_p2p_connection(P2PInterface())

        # 1. Child is received first. It is missing an input.
        child_wtxid_int = int(tx_orphan_bad_wit.getwtxid(), 16)
        bad_orphan_sender.send_and_ping(msg_inv([CInv(t=MSG_WTX, h=child_wtxid_int)]))
        bad_orphan_sender.wait_for_getdata([child_wtxid_int])
        bad_orphan_sender.send_and_ping(msg_tx(tx_orphan_bad_wit))

        # 2. Node requests the missing parent by txid.
        parent_txid_int = int(low_fee_parent["txid"], 16)
        bad_orphan_sender.wait_for_getdata([parent_txid_int])

        # 3. A different peer relays the parent. Package is not evaluated because the transactions
        # were not sent from the same peer.
        parent_sender.send_and_ping(msg_tx(low_fee_parent["tx"]))

        # 4. Transactions should not be in mempool.
        node_mempool = node.getrawmempool()
        assert low_fee_parent["txid"] not in node_mempool
        assert tx_orphan_bad_wit.rehash() not in node_mempool

        # 5. Have the other peer send the tx too, so that tx_orphan_bad_wit package is attempted.
        bad_orphan_sender.send_and_ping(msg_tx(low_fee_parent["tx"]))

        # The bad orphan sender should not be disconnected.
        bad_orphan_sender.sync_with_ping()

        # The peer that didn't provide the orphan should not be disconnected.
        parent_sender.sync_with_ping()

    @cleanup
    def test_parent_consensus_failure(self):
        self.log.info("Check opportunistic 1p1c logic with consensus-invalid parent causes disconnect of the correct peer")
        node = self.nodes[0]
        low_fee_parent = self.create_tx_below_mempoolminfee(self.wallet)
        high_fee_child = self.wallet.create_self_transfer(utxo_to_spend=low_fee_parent["new_utxo"], fee_rate=999*FEERATE_1SAT_VB)

        # Create invalid version of parent with a bad signature.
        tx_parent_bad_wit = tx_from_hex(low_fee_parent["hex"])
        tx_parent_bad_wit.wit.vtxinwit.append(CTxInWitness())
        tx_parent_bad_wit.wit.vtxinwit[0].scriptWitness.stack = [b'garbage']

        package_sender = node.add_p2p_connection(P2PInterface())
        fake_parent_sender = node.add_outbound_p2p_connection(P2PInterface(), p2p_idx=0)

        # 1. Child is received first. It is missing an input.
        child_wtxid_int = int(high_fee_child["tx"].getwtxid(), 16)
        package_sender.send_and_ping(msg_inv([CInv(t=MSG_WTX, h=child_wtxid_int)]))
        package_sender.wait_for_getdata([child_wtxid_int])
        package_sender.send_and_ping(msg_tx(high_fee_child["tx"]))

        # 2. Node requests the missing parent by txid.
        parent_txid_int = int(tx_parent_bad_wit.rehash(), 16)
        package_sender.wait_for_getdata([parent_txid_int])

        # 3. A different node relays the parent. The parent is first evaluated by itself and
        # rejected for being too low feerate. It is not evaluated as a package because the child was
        # sent from a different peer, so we don't find out that the child is consensus-invalid.
        fake_parent_sender.send_and_ping(msg_tx(tx_parent_bad_wit))

        # 4. Transactions should not be in mempool.
        node_mempool = node.getrawmempool()
        assert tx_parent_bad_wit.rehash() not in node_mempool
        assert high_fee_child["txid"] not in node_mempool

        self.log.info("Check that fake parent does not cause orphan to be deleted and real package can still be submitted")
        # 5. Child-sending should not have been punished and the orphan should remain in orphanage.
        # It can send the "real" parent transaction, and the package is accepted.
        parent_wtxid_int = int(low_fee_parent["tx"].getwtxid(), 16)
        package_sender.send_and_ping(msg_inv([CInv(t=MSG_WTX, h=parent_wtxid_int)]))
        package_sender.wait_for_getdata([parent_wtxid_int])
        package_sender.send_and_ping(msg_tx(low_fee_parent["tx"]))

        node_mempool = node.getrawmempool()
        assert low_fee_parent["txid"] in node_mempool
        assert high_fee_child["txid"] in node_mempool

    @cleanup
    def test_parent_fee_failure_from_other_announcer(self, version, num_padding_items):
        node = self.nodes[0]
        node.setmocktime(int(time.time()))

        # For v2 the padded parent must still meet the individual relay minimum.
        mempoolminfee = node.getmempoolinfo()["mempoolminfee"]
        low_fee_parent = self.wallet.create_self_transfer(fee_rate=mempoolminfee * Decimal("0.9"), confirmed_only=True, version=version)
        high_fee_child = self.wallet.create_self_transfer(utxo_to_spend=low_fee_parent["new_utxo"], fee_rate=3*mempoolminfee, version=version)

        # Same txid as the parent, but with a witness padded with standard-size stack items that
        # would fail script execution. Package feerate is checked before scripts.
        tx_parent_padded = tx_from_hex(low_fee_parent["hex"])
        padding = [b'\x01' * 80] * num_padding_items
        tx_parent_padded.wit.vtxinwit[0].scriptWitness.stack = padding + tx_parent_padded.wit.vtxinwit[0].scriptWitness.stack
        assert_equal(tx_parent_padded.rehash(), low_fee_parent["txid"])
        assert tx_parent_padded.getwtxid() != low_fee_parent["wtxid"]
        assert_greater_than(MAX_STANDARD_TX_WEIGHT, tx_parent_padded.get_weight())
        if version == 3:
            # Stay within TRUC limits so that the package fails on feerate, not TRUC checks.
            assert_greater_than_or_equal(TRUC_MAX_VSIZE, tx_parent_padded.get_vsize())
        # The honest pair is above mempoolminfee, the padded pair is below it.
        package_fee = low_fee_parent["fee"] + high_fee_child["fee"]
        if version == 2:
            assert_greater_than(low_fee_parent["fee"] * 1000 / tx_parent_padded.get_vsize(), node.getnetworkinfo()["relayfee"])
        honest_vsize = low_fee_parent["tx"].get_vsize() + high_fee_child["tx"].get_vsize()
        padded_vsize = tx_parent_padded.get_vsize() + high_fee_child["tx"].get_vsize()
        assert_greater_than(package_fee / honest_vsize * 1000, mempoolminfee)
        assert_greater_than(mempoolminfee, package_fee / padded_vsize * 1000)

        honest_peer = node.add_p2p_connection(P2PInterface())
        attacker = node.add_p2p_connection(P2PInterface())

        # 1. Honest peer announces and delivers the child. It is an orphan.
        child_wtxid_int = int(high_fee_child["tx"].getwtxid(), 16)
        honest_peer.send_and_ping(msg_inv([CInv(t=MSG_WTX, h=child_wtxid_int)]))
        node.bumpmocktime(NONPREF_PEER_TX_DELAY)
        honest_peer.wait_for_getdata([child_wtxid_int])
        honest_peer.send_and_ping(msg_tx(high_fee_child["tx"]))
        assert_equal([o["wtxid"] for o in node.getorphantxs(verbosity=1)], [high_fee_child["wtxid"]])

        # 2. Before the honest peer delivers the parent, the attacker announces the child's wtxid
        # (becoming one of its announcers) and sends the padded parent. Padded parent + child are
        # evaluated as a package and fail package feerate.
        attacker.send_and_ping(msg_inv([CInv(t=MSG_WTX, h=child_wtxid_int)]))
        with node.assert_debug_log(["package rejected"]):
            attacker.send_and_ping(msg_tx(tx_parent_padded))
        assert low_fee_parent["txid"] not in node.getrawmempool()
        assert high_fee_child["txid"] not in node.getrawmempool()

        # 3. The child must not be erased from the orphanage, for either announcer: the failure was
        # specific to the padded parent, not to the child.
        orphans = node.getorphantxs(verbosity=1)
        assert_equal([o["wtxid"] for o in orphans], [high_fee_child["wtxid"]])
        assert_equal(len(orphans[0]["from"]), 2)

        # 4. Node requests the missing parent by txid from the honest peer, which delivers it.
        # The honest parent + child are evaluated as a package and accepted.
        parent_txid_int = int(low_fee_parent["txid"], 16)
        node.bumpmocktime(NONPREF_PEER_TX_DELAY + TXID_RELAY_DELAY)
        honest_peer.wait_for_getdata([parent_txid_int])
        honest_peer.send_and_ping(msg_tx(low_fee_parent["tx"]))

        node_mempool = node.getrawmempool()
        assert low_fee_parent["txid"] in node_mempool
        assert high_fee_child["txid"] in node_mempool

    @cleanup
    def test_parent_without_witness_from_other_peer(self, wallet):
        node = self.nodes[0]
        node.setmocktime(int(time.time()))

        low_fee_parent = self.create_tx_below_mempoolminfee(wallet)
        high_fee_child = wallet.create_self_transfer(utxo_to_spend=low_fee_parent["new_utxo"], fee_rate=20*FEERATE_1SAT_VB)

        # Version of the parent without witness data, so that wtxid == txid. For a nonsegwit parent
        # this is the parent itself; for a segwit parent it is a witness-stripped copy that fails
        # script checks, but is rejected for low feerate before getting there.
        tx_parent_nowit = tx_from_hex(low_fee_parent["hex"])
        tx_parent_nowit.wit.vtxinwit = []
        assert_equal(tx_parent_nowit.getwtxid(), low_fee_parent["txid"])

        honest_peer = node.add_p2p_connection(P2PInterface())
        other_peer = node.add_p2p_connection(P2PInterface())

        # 1. Honest peer announces and delivers the child. It is an orphan.
        child_wtxid_int = int(high_fee_child["tx"].getwtxid(), 16)
        honest_peer.send_and_ping(msg_inv([CInv(t=MSG_WTX, h=child_wtxid_int)]))
        node.bumpmocktime(NONPREF_PEER_TX_DELAY)
        honest_peer.wait_for_getdata([child_wtxid_int])
        honest_peer.send_and_ping(msg_tx(high_fee_child["tx"]))
        assert_equal([o["wtxid"] for o in node.getorphantxs(verbosity=1)], [high_fee_child["wtxid"]])

        # 2. Before the node requests the parent from the honest peer, the other peer sends the
        # witnessless parent, which is rejected for low feerate.
        other_peer.send_and_ping(msg_tx(tx_parent_nowit))
        assert low_fee_parent["txid"] not in node.getrawmempool()
        assert_equal([o["wtxid"] for o in node.getorphantxs(verbosity=1)], [high_fee_child["wtxid"]])

        # 3. The node must still request the parent by txid from the honest peer, whose version
        # (with witness, if any) is accepted as a package with the child.
        parent_txid_int = int(low_fee_parent["txid"], 16)
        node.bumpmocktime(NONPREF_PEER_TX_DELAY + TXID_RELAY_DELAY)
        honest_peer.wait_for_getdata([parent_txid_int], timeout=10)
        honest_peer.send_and_ping(msg_tx(low_fee_parent["tx"]))

        node_mempool = node.getrawmempool()
        assert low_fee_parent["txid"] in node_mempool
        assert high_fee_child["txid"] in node_mempool

    @cleanup
    def test_multiple_parents(self):
        self.log.info("Check that node does not request more than 1 previously-rejected low feerate parent")

        node = self.nodes[0]
        node.setmocktime(int(time.time()))

        # 2-parent-1-child package where both parents are below mempool min feerate
        parent_low_1 = self.create_tx_below_mempoolminfee(self.wallet_nonsegwit)
        parent_low_2 = self.create_tx_below_mempoolminfee(self.wallet_nonsegwit)
        child_bumping = self.wallet_nonsegwit.create_self_transfer_multi(
            utxos_to_spend=[parent_low_1["new_utxo"], parent_low_2["new_utxo"]],
            fee_per_output=999*parent_low_1["tx"].get_vsize(),
        )

        peer_sender = node.add_outbound_p2p_connection(P2PInterface(), p2p_idx=1, connection_type="outbound-full-relay")

        # 1. Send both parents. Each should be rejected for being too low feerate.
        # Send unsolicited so that we can later check that no "getdata" was ever received.
        peer_sender.send_and_ping(msg_tx(parent_low_1["tx"]))
        peer_sender.send_and_ping(msg_tx(parent_low_2["tx"]))

        # parent_low_1 and parent_low_2 are rejected for being low feerate.
        assert parent_low_1["txid"] not in node.getrawmempool()
        assert parent_low_2["txid"] not in node.getrawmempool()

        # 2. Send child.
        peer_sender.send_and_ping(msg_tx(child_bumping["tx"]))

        # 3. Node should not request any parents, as it should recognize that it will not accept
        # multi-parent-1-child packages.
        node.bumpmocktime(GETDATA_WAIT)
        peer_sender.sync_with_ping()
        assert "getdata" not in peer_sender.last_message

    @cleanup
    def test_other_parent_in_mempool(self):
        self.log.info("Check opportunistic 1p1c fails if child already has another parent in mempool")
        node = self.nodes[0]

        # This parent needs CPFP
        parent_low = self.create_tx_below_mempoolminfee(self.wallet)
        # This parent does not need CPFP and can be submitted alone ahead of time
        parent_high = self.wallet.create_self_transfer(fee_rate=FEERATE_1SAT_VB*10, confirmed_only=True)
        child = self.wallet.create_self_transfer_multi(
            utxos_to_spend=[parent_high["new_utxo"], parent_low["new_utxo"]],
            fee_per_output=999*parent_low["tx"].get_vsize(),
        )

        peer_sender = node.add_outbound_p2p_connection(P2PInterface(), p2p_idx=1, connection_type="outbound-full-relay")

        # 1. Send first parent which will be accepted.
        peer_sender.send_and_ping(msg_tx(parent_high["tx"]))
        assert parent_high["txid"] in node.getrawmempool()

        # 2. Send child.
        peer_sender.send_and_ping(msg_tx(child["tx"]))

        # 3. Node requests parent_low. However, 1p1c fails because package-not-child-with-unconfirmed-parents
        parent_low_txid_int = int(parent_low["txid"], 16)
        peer_sender.wait_for_getdata([parent_low_txid_int])
        peer_sender.send_and_ping(msg_tx(parent_low["tx"]))

        node_mempool = node.getrawmempool()
        assert parent_high["txid"] in node_mempool
        assert parent_low["txid"] not in node_mempool
        assert child["txid"] not in node_mempool

        # Same error if submitted through submitpackage without parent_high
        package_hex_missing_parent = [parent_low["hex"], child["hex"]]
        result_missing_parent = node.submitpackage(package_hex_missing_parent)
        assert_equal(result_missing_parent["package_msg"], "package-not-child-with-unconfirmed-parents")

    @cleanup
    def test_parent_confirmed_after_fee_failure(self):
        self.log.info("Retry a retained child when its parent is mined without entering the mempool")
        node = self.nodes[0]
        parent = self.create_tx_below_mempoolminfee(self.wallet)
        # The child clears the mempool minimum alone, but cannot pay for both transactions.
        min_fee = node.getmempoolinfo()["mempoolminfee"]
        child = self.wallet.create_self_transfer(utxo_to_spend=parent["new_utxo"], fee_rate=min_fee * Decimal("1.2"))
        package_vsize = parent["tx"].get_vsize() + child["tx"].get_vsize()
        assert_greater_than(min_fee, (parent["fee"] + child["fee"]) * 1000 / package_vsize)

        peer = node.add_outbound_p2p_connection(P2PInterface(), p2p_idx=1)
        peer.send_and_ping(msg_tx(child["tx"]))
        peer.wait_for_getdata([int(parent["txid"], 16)])
        with node.assert_debug_log(["package rejected"]):
            peer.send_and_ping(msg_tx(parent["tx"]))
        assert_equal([o["wtxid"] for o in node.getorphantxs(verbosity=1)], [child["wtxid"]])
        assert parent["txid"] not in node.getrawmempool()

        self.generateblock(node, self.wallet.get_address(), [parent["hex"]])
        node.syncwithvalidationinterfacequeue()
        peer.sync_with_ping()
        assert child["txid"] in node.getrawmempool()
        assert_equal(node.getorphantxs(), [])

    def run_test(self):
        node = self.nodes[0]
        # To avoid creating transactions with the same txid (can happen if we set the same feerate
        # and reuse the same input as a previous transaction that wasn't successfully submitted),
        # we give each subtest a different nSequence for its transactions.
        self.sequence = MAX_BIP125_RBF_SEQUENCE

        self.wallet = MiniWallet(node)
        self.wallet_nonsegwit = MiniWallet(node, mode=MiniWalletMode.RAW_P2PK)
        self.generate(self.wallet_nonsegwit, 10)
        self.generate(self.wallet, 20)

        fill_mempool(self, node)

        self.log.info("Check that a package fee failure with a padded parent preserves the orphan")
        self.test_parent_fee_failure_from_other_announcer(version=2, num_padding_items=20)
        self.test_parent_fee_failure_from_other_announcer(version=3, num_padding_items=450)
        self.log.info("Check that a witness-stripped parent from another peer does not cancel orphan resolution")
        self.test_parent_without_witness_from_other_peer(self.wallet)
        self.log.info("Check that a nonsegwit parent from another peer does not cancel orphan resolution")
        self.test_parent_without_witness_from_other_peer(self.wallet_nonsegwit)

        self.log.info("Check opportunistic 1p1c logic when parent (txid != wtxid) is received before child")
        self.test_basic_parent_then_child(self.wallet)

        self.log.info("Check opportunistic 1p1c logic when parent (txid == wtxid) is received before child")
        self.test_basic_parent_then_child(self.wallet_nonsegwit)

        self.log.info("Check opportunistic 1p1c logic when child is received before parent")
        self.test_basic_child_then_parent()

        self.log.info("Check opportunistic 1p1c logic when 2 candidate children exist (parent txid != wtxid)")
        self.test_low_and_high_child(self.wallet)

        self.log.info("Check opportunistic 1p1c logic when 2 candidate children exist (parent txid == wtxid)")
        self.test_low_and_high_child(self.wallet_nonsegwit)

        self.test_orphan_consensus_failure()
        self.test_parent_consensus_failure()
        self.test_multiple_parents()
        self.test_other_parent_in_mempool()
        self.test_trimmed_package()
        self.test_parent_confirmed_after_fee_failure()


if __name__ == '__main__':
    PackageRelayTest(__file__).main()
