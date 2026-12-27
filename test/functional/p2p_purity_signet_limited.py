#!/usr/bin/env python3
# Copyright (c) 2026 The Bitcoin Purity developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or https://opensource.org/license/mit/.
"""The Signet chain check asks a pruned peer for a block that peer still serves.

The blocks are rebuilt from the times and nonces in data/purity_signet_limited.json,
see data/README.md. --gen-test-data mines them anew and takes minutes.
"""

import json
from pathlib import Path

from feature_purity_signet import PuritySignetTest
from feature_signet import signet_blocks
from test_framework.util import assert_equal

# A limited peer has to keep its last 288 blocks. It disconnects a peer that asks for a block
# more than 288 + 2 below its tip.
NODE_NETWORK_LIMITED_MIN_BLOCKS = 288
REFUSED = "Ignore block request below NODE_NETWORK_LIMITED threshold"
TEST_DATA = Path(__file__).resolve().parent / "data" / "purity_signet_limited.json"


class PuritySignetLimitedPeerTest(PuritySignetTest):
    def add_options(self, parser):
        parser.add_argument("--gen-test-data", dest="gen_test_data", default=False, action="store_true",
                            help="Mine the blocks and write their times and nonces to the test data file")

    def set_test_params(self):
        super().set_test_params()
        self.num_nodes = 2
        self.extra_args = [self.extra_args[0] + ["-prune=1"], self.extra_args[0]]

    def setup_network(self):
        if self.options.gen_test_data:
            self.data = {"timestamps": [], "nonces": []}
        else:
            self.data = json.loads(TEST_DATA.read_text())
            # The clocks stop at the last block, so the tip of the chain is recent whenever the test runs.
            for args in self.extra_args:
                args.append(f"-mocktime={self.data['timestamps'][-1]}")
        self.setup_nodes()

    def next_block(self):
        """Rebuild the next block from its stored time and nonce, or mine it and store them."""
        mine = self.options.gen_test_data
        index = self.nodes[0].getblockcount() + 1 - self.params["activation_height"]
        block = self.block(mine=mine, rfc6979=True, blocktime=None if mine else self.data["timestamps"][index])
        if mine:
            self.data["timestamps"].append(block.nTime)
            self.data["nonces"].append(block.nNonce)
        else:
            block.nNonce = self.data["nonces"][index]
            block.rehash()
        return block.serialize().hex()

    def run_test(self):
        pruned, full = self.nodes
        activation = self.params["activation_height"]
        tip = activation + NODE_NETWORK_LIMITED_MIN_BLOCKS + 3
        for raw in signet_blocks:
            for node in self.nodes:
                assert_equal(node.submitblock(raw), None)
        while pruned.getblockcount() < tip:
            raw = self.next_block()
            for node in self.nodes:
                assert_equal(node.submitblock(raw), None)

        def verified(node):
            peers = node.getpeerinfo()
            assert_equal(len(peers), 1)
            return peers[0]["signet_chain_verified"]

        self.log.info("A pruned peer is asked for a block it serves, a full peer for the activation block")
        with pruned.assert_debug_log([f"Verified Signet full-block peer=0 height={activation}"], unexpected_msgs=[REFUSED]), \
             full.assert_debug_log([f"Verified Signet full-block peer=0 height={tip}"]):
            self.connect_nodes(1, 0)
            self.wait_until(lambda: verified(pruned) and verified(full))

        self.log.info("The two stay connected and relay the next block")
        assert_equal(pruned.submitblock(self.next_block()), None)
        self.sync_blocks()
        assert_equal(len(full.getpeerinfo()), 1)

        if self.options.gen_test_data:
            TEST_DATA.write_text(json.dumps(self.data) + "\n")


if __name__ == "__main__":
    PuritySignetLimitedPeerTest(__file__).main()
