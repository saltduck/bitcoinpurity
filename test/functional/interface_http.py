#!/usr/bin/env python3
# Copyright (c) 2014-2021 The Bitcoin Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test the RPC HTTP basics."""

from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import assert_equal, assert_greater_than_or_equal, str_to_b64str

import http.client
import socket
import time
import urllib.parse

RPCSERVERTIMEOUT = 2

class HTTPBasicsTest (BitcoinTestFramework):
    def set_test_params(self):
        self.num_nodes = 3
        self.supports_cli = False

    def setup_network(self):
        self.setup_nodes()

    def run_test(self):

        #################################################
        # lowlevel check for http persistent connection #
        #################################################
        url = urllib.parse.urlparse(self.nodes[0].url)
        authpair = f'{url.username}:{url.password}'
        headers = {"Authorization": f"Basic {str_to_b64str(authpair)}"}

        conn = http.client.HTTPConnection(url.hostname, url.port)
        conn.connect()
        conn.request('POST', '/', '{"method": "getbestblockhash"}', headers)
        out1 = conn.getresponse().read()
        assert b'"error":null' in out1
        assert conn.sock is not None  #according to http/1.1 connection must still be open!

        #send 2nd request without closing connection
        conn.request('POST', '/', '{"method": "getchaintips"}', headers)
        out1 = conn.getresponse().read()
        assert b'"error":null' in out1  #must also response with a correct json-rpc message
        assert conn.sock is not None  #according to http/1.1 connection must still be open!
        conn.close()

        #same should be if we add keep-alive because this should be the std. behaviour
        headers = {"Authorization": f"Basic {str_to_b64str(authpair)}", "Connection": "keep-alive"}

        conn = http.client.HTTPConnection(url.hostname, url.port)
        conn.connect()
        conn.request('POST', '/', '{"method": "getbestblockhash"}', headers)
        out1 = conn.getresponse().read()
        assert b'"error":null' in out1
        assert conn.sock is not None  #according to http/1.1 connection must still be open!

        #send 2nd request without closing connection
        conn.request('POST', '/', '{"method": "getchaintips"}', headers)
        out1 = conn.getresponse().read()
        assert b'"error":null' in out1  #must also response with a correct json-rpc message
        assert conn.sock is not None  #according to http/1.1 connection must still be open!
        conn.close()

        #now do the same with "Connection: close"
        headers = {"Authorization": f"Basic {str_to_b64str(authpair)}", "Connection":"close"}

        conn = http.client.HTTPConnection(url.hostname, url.port)
        conn.connect()
        conn.request('POST', '/', '{"method": "getbestblockhash"}', headers)
        out1 = conn.getresponse().read()
        assert b'"error":null' in out1
        assert conn.sock is None  #now the connection must be closed after the response

        #node1 (2nd node) is running with disabled keep-alive option
        urlNode1 = urllib.parse.urlparse(self.nodes[1].url)
        authpair = f'{urlNode1.username}:{urlNode1.password}'
        headers = {"Authorization": f"Basic {str_to_b64str(authpair)}"}

        conn = http.client.HTTPConnection(urlNode1.hostname, urlNode1.port)
        conn.connect()
        conn.request('POST', '/', '{"method": "getbestblockhash"}', headers)
        out1 = conn.getresponse().read()
        assert b'"error":null' in out1

        #node2 (third node) is running with standard keep-alive parameters which means keep-alive is on
        urlNode2 = urllib.parse.urlparse(self.nodes[2].url)
        authpair = f'{urlNode2.username}:{urlNode2.password}'
        headers = {"Authorization": f"Basic {str_to_b64str(authpair)}"}

        conn = http.client.HTTPConnection(urlNode2.hostname, urlNode2.port)
        conn.connect()
        conn.request('POST', '/', '{"method": "getbestblockhash"}', headers)
        out1 = conn.getresponse().read()
        assert b'"error":null' in out1
        assert conn.sock is not None  #connection must be closed because bitcoind should use keep-alive by default

        # Check excessive request size
        conn = http.client.HTTPConnection(urlNode2.hostname, urlNode2.port)
        conn.connect()
        conn.request('GET', f'/{"x"*1000}', '', headers)
        out1 = conn.getresponse()
        assert_equal(out1.status, http.client.NOT_FOUND)

        conn = http.client.HTTPConnection(urlNode2.hostname, urlNode2.port)
        conn.connect()
        conn.request('GET', f'/{"x"*10000}', '', headers)
        out1 = conn.getresponse()
        assert_equal(out1.status, http.client.BAD_REQUEST)

        self.restart_node(2, extra_args=[f"-rpcservertimeout={RPCSERVERTIMEOUT}"])
        urlNode2 = urllib.parse.urlparse(self.nodes[2].url)
        authpair = f'{urlNode2.username}:{urlNode2.password}'
        headers = {"Authorization": f"Basic {str_to_b64str(authpair)}"}
        self.log.info("Check that -rpcservertimeout disconnects clients that never finish a request")
        # Valid requests that take minutes to send at their pace. Every read
        # restarts the idle timeout, so only a deadline for completing the
        # request can disconnect these clients.
        self.check_unfinished_request_timeout(urlNode2, f'GET /{"x" * 1000} HTTP/1.1\r\n\r\n'.encode(), RPCSERVERTIMEOUT / 4)
        # With a steady stream, a read is due whenever the deadline passes.
        self.check_unfinished_request_timeout(urlNode2, b'POST / HTTP/1.1\r\nContent-Length: 100000\r\n\r\n' + b"x" * 100000, 0.001)
        self.check_slow_request_keeps_connection(urlNode2, headers)

        # The node also closed the idle RPC connection of the test framework.
        self.nodes[2].wait_for_rpc_connection()
        self.stop_node(2)

    def check_unfinished_request_timeout(self, url, request, interval):
        sock = socket.create_connection((url.hostname, url.port))
        sock.settimeout(interval)
        start = time.monotonic()
        for i in range(len(request)):
            assert time.monotonic() - start < 10 * RPCSERVERTIMEOUT, "client still connected long after the deadline"
            try:
                sock.sendall(request[i:i + 1])
                assert_equal(sock.recv(1), b"")
                break
            except socket.timeout:
                continue
            except ConnectionError:
                break
        # libevent reads a coarse clock, so its timeouts can end slightly early.
        assert_greater_than_or_equal(time.monotonic() - start, RPCSERVERTIMEOUT - 0.1)
        sock.close()

    def check_slow_request_keeps_connection(self, url, headers):
        self.log.info("Check that the deadline ends once a request has been received")
        conn = http.client.HTTPConnection(url.hostname, url.port)
        conn.connect()

        def request_in_two_parts(body):
            conn.putrequest('POST', '/')
            for header, value in headers.items():
                conn.putheader(header, value)
            conn.putheader('Content-Length', str(len(body)))
            conn.endheaders()
            time.sleep(RPCSERVERTIMEOUT * 0.6)
            conn.send(body.encode())
            return conn.getresponse().read()

        # The request arrives within the deadline, but the response takes
        # longer than the deadline, counted from the first byte.
        assert b'"error":null' in request_in_two_parts(f'{{"method": "waitfornewblock", "params": [{RPCSERVERTIMEOUT * 1000}]}}')

        # The next request on the connection gets a full idle timeout and a
        # deadline of its own.
        time.sleep(RPCSERVERTIMEOUT * 0.6)
        assert b'"error":null' in request_in_two_parts('{"method": "getbestblockhash"}')
        conn.close()


if __name__ == '__main__':
    HTTPBasicsTest(__file__).main()
