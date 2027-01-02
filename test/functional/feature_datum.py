#!/usr/bin/env python3
# Copyright (c) 2026 The Bitcoin Purity developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or https://opensource.org/license/mit/.
"""Test the embedded DATUM Stratum V1 subsystem."""

import json
import socket
import time

from test_framework.address import ADDRESS_BCRT1_UNSPENDABLE
from test_framework.netutil import test_ipv6_local
from test_framework.segwit_addr import encode_segwit_address
from test_framework.test_framework import BitcoinTestFramework, SkipTest
from test_framework.test_node import ErrorMatch
from test_framework.util import assert_equal, assert_raises_rpc_error, p2p_port, rpc_port


class StratumClient:
    def __init__(self, port, *, response_timeout=None):
        self.socket = socket.create_connection(("127.0.0.1", port), timeout=3)
        self.response_timeout = response_timeout
        self.stream = self.socket.makefile("rb")

    def close(self):
        self.stream.close()
        self.socket.close()

    def send(self, request_id, method, params):
        message = json.dumps({"id": request_id, "method": method, "params": params})
        self.socket.sendall((message + "\n").encode())

    def receive(self, *, timeout=None):
        if timeout is None:
            timeout = self.response_timeout
        previous_timeout = self.socket.gettimeout()
        self.socket.settimeout(previous_timeout if timeout is None else timeout)
        try:
            line = self.stream.readline()
        finally:
            self.socket.settimeout(previous_timeout)
        if not line:
            raise ConnectionError("Stratum connection closed")
        return json.loads(line)

    def receive_id(self, request_id):
        messages = []
        while True:
            message = self.receive()
            messages.append(message)
            if message.get("id") == request_id:
                return message, messages


class DatumTest(BitcoinTestFramework):
    def set_test_params(self):
        self.setup_clean_chain = True
        self.num_nodes = 1
        self.datum_port = p2p_port(11)

    def skip_test_if_missing_module(self):
        if not self.is_datum_compiled():
            raise SkipTest("embedded DATUM support not compiled")

    def setup_network(self):
        self.setup_nodes()

    def setup_nodes(self):
        self.add_nodes(self.num_nodes)

    def assert_bad_config(self, extra_args, message):
        self.nodes[0].assert_start_raises_init_error(
            extra_args=["-server=1", "-datum=1", *extra_args],
            expected_msg=message,
            match=ErrorMatch.PARTIAL_REGEX,
        )

    def connect(self):
        return StratumClient(self.datum_port, response_timeout=3 * self.options.timeout_factor)

    def run_test(self):
        node = self.nodes[0]

        self.log.info("Runtime default is disabled and opens no Stratum listener")
        self.start_node(0, extra_args=["-server=1"])
        assert_equal(node.getdatuminfo()["enabled"], False)
        assert_raises_rpc_error(-1, "DATUM is not running", node.setdatumdiff, 1024)
        try:
            self.connect()
            raise AssertionError("DATUM port listened while datum=0")
        except ConnectionRefusedError:
            pass
        self.stop_node(0)

        base = [
            f"-datumport={self.datum_port}",
            "-datumuser=miner",
            "-datumpassword=secret",
            f"-datumaddress={ADDRESS_BCRT1_UNSPENDABLE}",
        ]
        self.log.info("Reject invalid DATUM configuration")
        self.assert_bad_config(base + ["-datumport=0"], "-datumport must be between 1 and 65535")
        self.assert_bad_config(base + ["-datumdiff=0"], "-datumdiff must be between 1 and 2147483647")
        self.assert_bad_config(base + ["-datummaxclients=0"], "-datummaxclients must be between 1 and 4096")
        self.assert_bad_config(base + ["-datummaxclients=2", "-datummaxperip=3"], "-datummaxperip must be positive")
        self.assert_bad_config(base + ["-datumlisten=localhost"], "-datumlisten must be a numeric IPv4 or IPv6 address")
        self.assert_bad_config(base + ["-datumrpcurl=http://127.0.0.1:notaport"], "-datumrpcurl must be a loopback HTTP URL")
        self.assert_bad_config(base + ["-datumrpcurl=http://192.0.2.1:18443"], "-datumrpcurl must be a loopback HTTP URL")
        self.assert_bad_config(base + ["-datumrpcuser=only-user"], "-datumrpcuser and -datumrpcpassword must be configured together")
        self.assert_bad_config(base + [f"-datumuser={'u' * 192}"], "-datumuser must be at most 191 bytes")
        self.assert_bad_config(base + [f"-datumcoinbasetag={'t' * 64}"], "-datumcoinbasetag must be at most 63 bytes")
        self.assert_bad_config(base + ["-datumupnp=1"], "-datumupnp=1 requires -datumauth=1")
        self.assert_bad_config([arg for arg in base if not arg.startswith("-datumaddress=")], "-datumaddress is missing or invalid")
        no_address = [arg for arg in base if not arg.startswith("-datumaddress=")]
        for witprog in [bytes(40), bytes(2)]:
            # Unknown witness versions are anyone-can-spend; 42-byte scripts also violate RDTS in a coinbase.
            unknown_witness = encode_segwit_address("bcrt", 2, witprog)
            self.assert_bad_config(no_address + [f"-datumaddress={unknown_witness}"], "-datumaddress produces a payout script that Purity coinbase rules reject")
        self.assert_bad_config([arg for arg in base if not arg.startswith("-datumpassword=")] + ["-datumauth=1"], "authentication requires -datumuser and -datumpassword")

        self.log.info("Authentication is disabled by default")
        default_base = [arg for arg in base if not arg.startswith("-datumuser=") and not arg.startswith("-datumpassword=")]
        self.start_node(0, extra_args=["-server=1", "-datum=1", *default_base])
        assert_equal(node.getdatuminfo()["share_difficulty"], 262144)
        self.wait_until(lambda: self._can_connect(), timeout=10)
        anonymous_client = self.connect()
        self.wait_until(lambda: node.getdatuminfo()["authorized_clients"] == 1, timeout=5)
        anonymous_client.close()
        self.stop_node(0)

        self.log.info("Start DATUM using the node RPC cookie fallback with authentication enabled")
        enabled = ["-server=1", "-datum=1", "-datumdiff=1", "-datumauth=1", *base]
        # A local RPC connection must work even with an unusable process proxy.
        proxy_env = {"http_proxy": "http://127.0.0.1:0", "no_proxy": "", "NO_PROXY": ""}
        self.start_node(0, extra_args=enabled, env=proxy_env)
        self.wait_until(lambda: self._can_connect(), timeout=10)
        info = node.getdatuminfo()
        assert_equal(info["enabled"], True)
        assert_equal(info["running"], True)
        assert_equal(info["status"], "Running")
        assert_equal(info["upnp"], False)
        assert_equal(info["auth_required"], True)
        assert_equal(info["share_difficulty"], 1)
        assert_equal(info["port_mapping"]["requested"], False)
        assert_equal(info["port_mapping"]["active"], False)
        assert_equal(info["current_job"]["height"], info["current_height"])
        assert "block_submission" in info
        assert "session_accepted_difficulty" not in info
        assert "session_best_share_difficulty" not in info
        serialized_info = json.dumps(info, default=str)
        for private_field in ["worker", "remote_host", "user_agent", "datumpassword", "datumrpcpassword"]:
            assert private_field not in serialized_info

        self.log.info("Enforce per-IP connection bounds and authentication timeout")
        clients = [self.connect() for _ in range(4)]
        rejected = self.connect()
        self.wait_until(lambda: self._is_closed(rejected.socket), timeout=3)
        rejected.close()
        for bounded_client in clients:
            bounded_client.close()
        timed_out = self.connect()
        self.wait_until(lambda: self._is_closed(timed_out.socket), timeout=12)
        timed_out.close()

        self.log.info("Subscribe exposes no usable work before authorization")
        client = self.connect()
        client.send(1, "mining.subscribe", ["bitaxe/test"])
        subscribe = client.receive()
        assert_equal(subscribe["id"], 1)
        client.socket.settimeout(0.2)
        try:
            extra = client.socket.recv(1)
            assert_equal(extra, b"")
        except socket.timeout:
            pass
        client.socket.settimeout(3)
        client.send(2, "mining.submit", ["miner.worker", "badjob", "0000000000000000", "00000000", "00000000"])
        assert_equal(client.receive()["error"][1], "unauthorized")
        client.send(3, "mining.authorize", ["miner.worker", "secret"])
        authorize = client.receive()
        assert_equal(authorize["result"], True)
        messages = [client.receive(), client.receive()]
        assert_equal({message.get("method") for message in messages}, {"mining.set_difficulty", "mining.notify"})
        notify = next(message for message in messages if message.get("method") == "mining.notify")
        coinbase1 = bytes.fromhex(notify["params"][2])
        assert_equal(coinbase1[42], 0x51)  # Canonical BIP34 OP_1 for regtest height 1.

        self.log.info("Hot-reload the fixed share difficulty for the connected miner")
        assert_equal(node.setdatumdiff(1024), {"difficulty": 1024})
        reloaded_messages = [client.receive(), client.receive()]
        assert_equal({message.get("method") for message in reloaded_messages}, {"mining.set_difficulty", "mining.notify"})
        set_difficulty = next(message for message in reloaded_messages if message.get("method") == "mining.set_difficulty")
        assert_equal(set_difficulty["params"], [1024])
        assert_equal(node.getdatuminfo()["share_difficulty"], 1024)
        assert_raises_rpc_error(-1, "between 1 and 2147483647", node.setdatumdiff, 0)

        previous_height = node.getdatuminfo()["current_height"]
        self.generatetoaddress(node, 1, ADDRESS_BCRT1_UNSPENDABLE)
        self.wait_until(lambda: node.getdatuminfo()["current_height"] == previous_height + 1, timeout=5)

        self.log.info("Refresh the job every work update period even when the template is unchanged")
        # The block above triggers an immediate burst of notifies. With an empty mempool the template does not
        # change afterwards, so the next notify must come from the periodic 30s refresh (plus up to ~27s of notify
        # pacing, depending on the client's thread slot). When the refresh counted fixed-size sleeps instead of
        # using a deadline, it could slip to minutes on platforms with coarse sleep granularity, letting miners'
        # work go stale and stratum proxies drop the connection.
        block_height = node.getdatuminfo()["current_height"]
        block_time = time.monotonic()
        block_notify = None
        while True:
            message = client.receive(timeout=65)
            if message.get("method") != "mining.notify":
                continue
            if time.monotonic() - block_time < 5:
                block_notify = message["params"]
                continue
            break
        refresh_elapsed = time.monotonic() - block_time
        assert block_notify is not None
        assert refresh_elapsed < 60, f"job refresh took {refresh_elapsed:.1f}s"
        refresh = message["params"]
        assert refresh[0] != block_notify[0]  # new job id
        assert_equal(refresh[1], block_notify[1])  # same previous block
        assert_equal(refresh[8], False)  # not a clean job
        assert_equal(node.getdatuminfo()["current_height"], block_height)
        client.close()

        self.log.info("Reject wrong credentials and accept the base username")
        for request_id, username, password in [(4, "wrong", "secret"), (5, "miner", "wrong"), (8, "miner.", "secret"), (9, "miner.bad\nworker", "secret")]:
            client = self.connect()
            client.send(request_id, "mining.authorize", [username, password])
            assert_equal(client.receive()["result"], False)
            client.close()

        self.log.info("Reject, log and count mining.submit before subscribe")
        # A connection of its own: the reject counts, and the rate-limit check below expects
        # the first rejected share of its connection to be logged.
        unsubscribed = self.connect()
        unsubscribed.send(10, "mining.authorize", ["miner", "secret"])
        assert_equal(unsubscribed.receive()["result"], True)
        with node.assert_debug_log(expected_msgs=["Stratum share rejected: worker=miner reason=not-subscribed"]):
            unsubscribed.send(12, "mining.submit", ["miner", "badjob", "0000000000000000", "00000000", "00000000"])
            assert_equal(unsubscribed.receive()["error"], [25, "not-subscribed", None])
        unsubscribed.close()

        client = self.connect()
        client.send(6, "mining.authorize", ["miner", "secret"])
        assert_equal(client.receive()["result"], True)

        self.log.info("Configure version rolling and enforce submit rate limits")
        client.send(7, "mining.configure", [["version-rolling"], {"version-rolling.mask": "1fffe000"}])
        configure, seen = client.receive_id(7)
        assert_equal(configure["result"]["version-rolling"], True)
        if not any(message.get("method") == "mining.set_version_mask" for message in seen):
            assert_equal(client.receive()["method"], "mining.set_version_mask")
        client.send(11, "mining.subscribe", ["bitaxe/test"])
        subscribe, _ = client.receive_id(11)
        assert_equal(subscribe["error"], None)
        with node.assert_debug_log(expected_msgs=["Stratum share rejected: worker=miner reason=unknown-work"]):
            for request_id in range(1000, 1300):
                client.send(request_id, "mining.submit", ["miner", "badjob", "0000000000000000", "00000000", "00000000"])
            # Subscribed and authorized, so job notifications may interleave with the submit responses.
            responses = []
            while len(responses) < 300:
                message = client.receive()
                if message.get("id") is not None:
                    responses.append(message)
            rate_limited = [response for response in responses if response.get("error") and response["error"][1] == "rate-limit"]
            assert rate_limited
            # Not 25, which is "not subscribed" and may make a miner resubscribe
            assert all(response["error"][0] == 20 for response in rate_limited)
        session_rejected = node.getdatuminfo()["session_rejected_shares"]
        assert session_rejected > 0
        client.close()
        self.wait_until(lambda: node.getdatuminfo()["clients"] == 0, timeout=5)
        disconnected_info = node.getdatuminfo()
        assert_equal(disconnected_info["rejected_shares"], 0)
        assert disconnected_info["session_rejected_shares"] >= session_rejected

        self.log.info("Disconnect malformed JSON and oversized messages")
        for payload in [b"not-json\n", b"{" + b"a" * (16 * 1024) + b"\n"]:
            client = self.connect()
            client.socket.sendall(payload)
            self.wait_until(lambda: self._is_closed(client.socket), timeout=3)
            client.close()

        partial = self.connect()
        partial.socket.sendall(b'{"id":99,"method":"mining.authorize"')
        partial.close()
        client = self.connect()
        client.send(19, "mining.authorize", ["miner", "secret"])
        assert_equal(client.receive()["result"], True)
        client.close()

        self.log.info("Throttle rapid failed authentication attempts")
        client = self.connect()
        for request_id in range(20, 25):
            client.send(request_id, "mining.authorize", ["wrong", "wrong"])
            assert_equal(client.receive()["result"], False)
        client.close()
        cooled_down = self.connect()
        self.wait_until(lambda: self._is_closed(cooled_down.socket), timeout=3)
        cooled_down.close()

        with node.assert_debug_log(expected_msgs=["[datum] subsystem stopped"]):
            self.stop_node(0)

        if test_ipv6_local():
            self.log.info("Check direct IPv6 loopback RPC with a process proxy configured")
            self.start_node(0, extra_args=[*enabled, "-rpcbind=127.0.0.1", "-rpcbind=[::1]",
                                            "-rpcallowip=127.0.0.1", "-rpcallowip=::1",
                                            f"-datumrpcurl=http://[::1]:{rpc_port(0)}"], env=proxy_env)
            self.wait_until(lambda: node.getdatuminfo()["current_height"] > 0)
            self.stop_node(0)

        self.log.info("Stop DATUM while waiting for its first template")
        with socket.socket() as unused_rpc:
            # Reserve a loopback port without accepting any template requests.
            unused_rpc.bind(("127.0.0.1", 0))
            rpc_url = f"http://127.0.0.1:{unused_rpc.getsockname()[1]}"
            with node.assert_debug_log(expected_msgs=["Waiting for our first job before starting listening server"], timeout=10):
                self.start_node(0, extra_args=[*enabled, f"-datumrpcurl={rpc_url}"], env=proxy_env)
            with node.assert_debug_log(expected_msgs=["[datum] subsystem stopped"]):
                self.stop_node(0)

    def _can_connect(self):
        try:
            client = self.connect()
            client.close()
            return True
        except OSError:
            return False

    @staticmethod
    def _is_closed(sock):
        try:
            return sock.recv(1) == b""
        except socket.timeout:
            return False
        except ConnectionResetError:
            return True


if __name__ == "__main__":
    DatumTest(__file__).main()
