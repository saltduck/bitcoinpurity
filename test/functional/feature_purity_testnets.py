#!/usr/bin/env python3
# Distributed under the MIT software license, see the accompanying
# file COPYING or https://opensource.org/license/mit/.
"""Exercise independent Purity test networks through the height-3 fork."""

import copy
import json
from pathlib import Path

from test_framework.messages import MAGIC_BYTES
from test_framework.test_node import ErrorMatch
from test_framework.blocktools import create_block, create_coinbase
from test_framework.p2p import P2PInterface
from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import assert_equal, write_config


class PurityTestnetsTest(BitcoinTestFramework):
    def set_test_params(self):
        self.num_nodes = 3
        self.setup_clean_chain = True

    def setup_network(self):
        self.add_nodes(self.num_nodes)
        example = Path(self.config["environment"]["SRCDIR"]) / "contrib/purity-testnet/testnets.json"
        self.params = json.loads(example.read_text(encoding="utf-8"))
        # An arbitrary name that was not known when the node was built.
        networks = self.params["networks"]
        networks["fork-check"] = networks.pop("branchlab")
        del networks["fork-check"]["branch"]
        del networks["puritytest2"]["branch"]
        networks["fork-check"]["dns_seeds"] = ["seed.invalid"]
        networks["fork-check"]["fixed_seed_nodes"] = ["192.0.2.1:29333"]
        for node, name in zip(self.nodes, ("puritytest", "puritytest2", "fork-check")):
            node.chain = "testnet-" + name
            MAGIC_BYTES[node.chain] = bytes.fromhex(networks[name]["magic"])
            (node.datadir_path / "testnets.json").write_text(json.dumps(self.params), encoding="utf-8")
            write_config(node.bitcoinconf, n=node.index, chain=node.chain, extra_config="bind=127.0.0.1\n")
        self.start_nodes()

    def run_test(self):
        for node in self.nodes:
            assert_equal(node.getblockchaininfo()["chain"], node.chain.removeprefix("testnet-"))
            node.add_p2p_connection(P2PInterface()).sync_with_ping()

        # Precomputed proof of work for three blocks one second apart.
        # Only the first network requires an ASERT adjustment at height 3.
        for node, genesis, nonces, third_bits in (
            (self.nodes[0], "000007575d95051f42143e01a8c7987be2d2e0ada2254509bc00aa0bebe1eb2b", [132195, 52558, 367733], "1e1fd8df"),
            (self.nodes[1], "000018ec161180293db85c40dabc8e66b38b18b93451841ec2f8bd9073ce4fd5", [253134, 35811, 105587], "1e1fffff"),
        ):
            assert_equal(node.getbestblockhash(), genesis)
            for height, nonce in enumerate(nonces, start=1):
                bits = third_bits if height == 3 else "1e1fffff"
                assert_equal(node.getmininginfo()["next"]["bits"], bits)
                block = create_block(int(node.getbestblockhash(), 16), create_coinbase(height), 1767225600 + height)
                block.nBits = int(bits, 16)
                block.nNonce = nonce
                assert_equal(node.submitblock(block.serialize().hex()), None)
                assert_equal(node.getblockcount(), height)
            tip = node.getbestblockhash()
            self.restart_node(node.index)
            assert_equal(node.getbestblockhash(), tip)

        self.stop_node(2)
        node = self.nodes[2]
        path = node.datadir_path / "edited.json"
        for edit, error in (
            ({"branch": "not-the-branch-for-this-test"}, "requires Git branch"),
            ({"magic": "d6a3f19c"}, "Duplicate magic"),
            ({"rpc_port": 28333}, "Conflicting P2P"),
            ({"consensus": {"target_spacing": 0}}, "Invalid consensus"),
            ({"consensus": {"half_life": 900}}, "Testnet consensus, genesis or magic changed"),
            ({"genesis": {"nonce": 1}}, "Invalid genesis"),
            ({"fixed_seed_nodes": ["seed.invalid"]}, "Fixed seed"),
        ):
            updated = copy.deepcopy(self.params)
            profile = updated["networks"]["fork-check"]
            for key, value in edit.items():
                if isinstance(value, dict):
                    profile[key].update(value)
                else:
                    profile[key] = value
            path.write_text(json.dumps(updated), encoding="utf-8")
            node.assert_start_raises_init_error(["-testnetparams=edited.json"], error, match=ErrorMatch.PARTIAL_REGEX)
        self.start_node(2)


if __name__ == "__main__":
    PurityTestnetsTest(__file__).main()
