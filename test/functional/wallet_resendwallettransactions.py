#!/usr/bin/env python3
# Copyright (c) 2017-2022 The Bitcoin Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test periodic and manual wallet transaction rebroadcast."""
import time

from decimal import Decimal

from test_framework.blocktools import (
    create_block,
    create_coinbase,
)
from test_framework.messages import DEFAULT_MEMPOOL_EXPIRY_HOURS
from test_framework.p2p import P2PTxInvStore
from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import (
    assert_equal,
    assert_raises_rpc_error,
    get_fee,
    try_rpc,
)

class ResendWalletTransactionsTest(BitcoinTestFramework):
    def add_options(self, parser):
        self.add_wallet_options(parser)

    def set_test_params(self):
        self.num_nodes = 1

    def skip_test_if_missing_module(self):
        self.skip_if_no_wallet()

    def test_manual_rebroadcast(self):
        self.log.info("Manually rebroadcast incoming and outgoing wallet transactions")
        node = self.nodes[0]
        node.createwallet("manual", descriptors=self.options.descriptors, load_on_startup=True)
        wallet = node.get_wallet_rpc("manual")
        default_wallet = node.get_wallet_rpc(self.default_wallet_name)

        confirmed = default_wallet.sendtoaddress(wallet.getnewaddress(), 1)
        block = self.generatetoaddress(node, 1, wallet.getnewaddress())[0]
        coinbase = node.getblock(block)["tx"][0]
        assert_raises_rpc_error(-8, "txid must be of length 64", wallet.rebroadcastwallettx, "00")
        assert_raises_rpc_error(-8, "tx is confirmed", wallet.rebroadcastwallettx, confirmed)
        assert_raises_rpc_error(-8, "tx is a coinbase", wallet.rebroadcastwallettx, coinbase)

        incoming = default_wallet.sendtoaddress(wallet.getnewaddress(), 1, replaceable=True)
        outgoing = wallet.sendtoaddress(default_wallet.getnewaddress(), 0.5)
        node.syncwithvalidationinterfacequeue()
        assert_raises_rpc_error(-8, "not in wallet", default_wallet.rebroadcastwallettx, coinbase)

        peer = node.add_p2p_connection(P2PTxInvStore())
        assert_equal(wallet.rebroadcastwallettx(txid=incoming), None)
        node.bumpmocktime(600)  # Advance the peer's inventory trickle timer.
        peer.wait_for_broadcast([wallet.gettransaction(incoming)["wtxid"]])
        assert_equal(wallet.rebroadcastwallettx(outgoing), None)
        node.bumpmocktime(600)
        peer.wait_for_broadcast([wallet.gettransaction(txid)["wtxid"] for txid in (incoming, outgoing)])

        default_wallet.bumpfee(incoming)
        self.generate(node, 1)
        assert_raises_rpc_error(-8, "tx is conflicted", wallet.rebroadcastwallettx, incoming)

        mocktime_arg = f"-mocktime={node.getblockheader(node.getbestblockhash())['time']}"
        self.restart_node(0, extra_args=[mocktime_arg, "-walletbroadcast=0"])
        wallet = node.get_wallet_rpc("manual")
        offline = wallet.sendtoaddress(wallet.getnewaddress(), 0.1)
        assert_raises_rpc_error(-1, "Wallet broadcast is disabled", wallet.rebroadcastwallettx, offline)
        wallet.abandontransaction(offline)

        self.restart_node(0, extra_args=[mocktime_arg])
        wallet = node.get_wallet_rpc("manual")
        assert_raises_rpc_error(-8, "tx is abandoned", wallet.rebroadcastwallettx, offline)

    def run_test(self):
        node = self.nodes[0]  # alias

        peer_first = node.add_p2p_connection(P2PTxInvStore())

        self.log.info("Create a new transaction and wait until it's broadcast")
        parent_utxo, indep_utxo = node.listunspent()[:2]
        addr = node.getnewaddress()
        txid = node.send(outputs=[{addr: 1}], inputs=[parent_utxo])["txid"]

        # Can take a few seconds due to transaction trickling
        peer_first.wait_for_broadcast([txid])

        # Add a second peer since txs aren't rebroadcast to the same peer (see m_tx_inventory_known_filter)
        peer_second = node.add_p2p_connection(P2PTxInvStore())

        self.log.info("Create a block")
        # Create and submit a block without the transaction.
        # Transactions are only rebroadcast if there has been a block at least five minutes
        # after the last time we tried to broadcast. Use mocktime and give an extra minute to be sure.
        block_time = int(time.time()) + 6 * 60
        node.setmocktime(block_time)
        block = create_block(int(node.getbestblockhash(), 16), create_coinbase(node.getblockcount() + 1), block_time)
        block.solve()
        node.submitblock(block.serialize().hex())

        # Set correct m_best_block_time, which is used in ResubmitWalletTransactions
        node.syncwithvalidationinterfacequeue()
        now = int(time.time())

        # Transaction should not be rebroadcast within first 12 hours
        # Leave 2 mins for buffer
        twelve_hrs = 12 * 60 * 60
        two_min = 2 * 60
        node.setmocktime(now + twelve_hrs - two_min)
        node.mockscheduler(60)  # Tell scheduler to call MaybeResendWalletTxs now
        assert_equal(int(txid, 16) in peer_second.get_invs(), False)

        self.log.info("Bump time & check that transaction is rebroadcast")
        # Transaction should be rebroadcast approximately 24 hours in the future,
        # but can range from 12-36. So bump 36 hours to be sure.
        with node.assert_debug_log(['resubmit 1 unconfirmed transactions']):
            node.setmocktime(now + 36 * 60 * 60)
            # Tell scheduler to call MaybeResendWalletTxs now.
            node.mockscheduler(60)
        # Give some time for trickle to occur
        node.setmocktime(now + 36 * 60 * 60 + 600)
        peer_second.wait_for_broadcast([txid])

        self.log.info("Chain of unconfirmed not-in-mempool txs are rebroadcast")
        # This tests that the node broadcasts the parent transaction before the child transaction.
        # To test that scenario, we need a method to reliably get a child transaction placed
        # in mapWallet positioned before the parent. We cannot predict the position in mapWallet,
        # but we can observe it using listreceivedbyaddress and other related RPCs.
        #
        # So we will create the child transaction, use listreceivedbyaddress to see what the
        # ordering of mapWallet is, if the child is not before the parent, we will create a new
        # child (via bumpfee) and remove the old child (via removeprunedfunds) until we get the
        # ordering of child before parent.
        child_inputs = [{"txid": txid, "vout": 0}]
        child_txid = node.sendall(recipients=[addr], inputs=child_inputs)["txid"]
        # Get the child tx's info for manual bumping
        child_tx_info = node.gettransaction(txid=child_txid, verbose=True)
        child_output_value = child_tx_info["decoded"]["vout"][0]["value"]
        # Include an additional 1 vbyte buffer to handle when we have a smaller signature
        additional_child_fee = get_fee(child_tx_info["decoded"]["vsize"] + 1, Decimal(0.00001100))
        while True:
            txids = node.listreceivedbyaddress(minconf=0, address_filter=addr)[0]["txids"]
            if txids == [child_txid, txid]:
                break
            # Manually bump the tx
            # The inputs and the output address stay the same, just changing the amount for the new fee
            child_output_value -= additional_child_fee
            bumped_raw = node.createrawtransaction(inputs=child_inputs, outputs=[{addr: child_output_value}])
            bumped = node.signrawtransactionwithwallet(bumped_raw)
            bumped_txid = node.decoderawtransaction(bumped["hex"])["txid"]
            # Sometimes we will get a signature that is a little bit shorter than we expect which causes the
            # feerate to be a bit higher, then the followup to be a bit lower. This results in a replacement
            # that can't be broadcast. We can just skip that and keep grinding.
            if try_rpc(-26, "insufficient fee, rejecting replacement", node.sendrawtransaction, bumped["hex"]):
                continue
            # The scheduler queue creates a copy of the added tx after
            # send/bumpfee and re-adds it to the wallet (undoing the next
            # removeprunedfunds). So empty the scheduler queue:
            node.syncwithvalidationinterfacequeue()
            node.removeprunedfunds(child_txid)
            child_txid = bumped_txid
        entry_time = node.getmempoolentry(child_txid)["time"]

        block_time = entry_time + 6 * 60
        node.setmocktime(block_time)
        block = create_block(int(node.getbestblockhash(), 16), create_coinbase(node.getblockcount() + 1), block_time)
        block.solve()
        node.submitblock(block.serialize().hex())
        # Set correct m_best_block_time, which is used in ResubmitWalletTransactions
        node.syncwithvalidationinterfacequeue()

        evict_time = block_time + 60 * 60 * DEFAULT_MEMPOOL_EXPIRY_HOURS + 5
        # Flush out currently scheduled resubmit attempt now so that there can't be one right between eviction and check.
        with node.assert_debug_log(['resubmit 2 unconfirmed transactions']):
            node.setmocktime(evict_time)
            node.mockscheduler(60)

        # Evict these txs from the mempool
        indep_send = node.send(outputs=[{node.getnewaddress(): 1}], inputs=[indep_utxo])
        node.getmempoolentry(indep_send["txid"])
        assert_raises_rpc_error(-5, "Transaction not in mempool", node.getmempoolentry, txid)
        assert_raises_rpc_error(-5, "Transaction not in mempool", node.getmempoolentry, child_txid)

        # Rebroadcast and check that parent and child are both in the mempool
        resend_time = evict_time + 36 * 60 * 60  # 36 hrs is the upper limit of the resend timer
        with node.assert_debug_log(['resubmit 2 unconfirmed transactions']):
            node.setmocktime(resend_time)
            node.mockscheduler(60)
        node.getmempoolentry(txid)
        node.getmempoolentry(child_txid)

        self.log.info("Manually resubmit an evicted wallet transaction")
        # Evict before the newly restarted wallet's automatic rebroadcast timer can fire.
        self.restart_node(0, extra_args=[f"-mocktime={resend_time}", "-mempoolexpiry=1"])
        node.getmempoolentry(txid)
        node.setmocktime(resend_time + 60 * 60 + 5)
        node.send(outputs=[{node.getnewaddress(): 1}], inputs=[node.listunspent(minconf=1)[0]])
        assert_raises_rpc_error(-5, "Transaction not in mempool", node.getmempoolentry, txid)
        assert_raises_rpc_error(-1, "bad-txns-inputs-missingorspent", node.rebroadcastwallettx, child_txid)
        assert_equal(node.rebroadcastwallettx(txid), None)
        node.getmempoolentry(txid)
        assert_raises_rpc_error(-5, "Transaction not in mempool", node.getmempoolentry, child_txid)

        self.test_manual_rebroadcast()


if __name__ == '__main__':
    ResendWalletTransactionsTest(__file__).main()
