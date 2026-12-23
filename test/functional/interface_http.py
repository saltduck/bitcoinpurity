#!/usr/bin/env python3
# Copyright (c) 2014-2021 The Bitcoin Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test the RPC HTTP basics."""

from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import assert_equal, assert_greater_than_or_equal, str_to_b64str

import http.client
import signal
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
        self.check_pipelined_request_timeout(urlNode2, authpair)
        if hasattr(signal, "SIGSTOP"):
            self.check_request_completed_after_deadline(urlNode2, authpair)
        self.check_slow_request_keeps_connection(urlNode2, headers)

        # The node also closed the idle RPC connection of the test framework.
        self.nodes[2].wait_for_rpc_connection()
        self.stop_node(2)

    def check_unfinished_request_timeout(self, url, request, interval):
        sock = socket.create_connection((url.hostname, url.port))
        start = time.monotonic()
        self.send_until_disconnected(sock, request, interval, start)

    def send_until_disconnected(self, sock, data, interval, start):
        """Send one byte per interval until the node disconnects, which it
        must not do before the deadline of a request that began at start."""
        sock.settimeout(interval)
        for i in range(len(data)):
            assert time.monotonic() - start < 10 * RPCSERVERTIMEOUT, "client still connected long after the deadline"
            try:
                sock.sendall(data[i:i + 1])
                assert_equal(sock.recv(1), b"")
                break
            except socket.timeout:
                continue
            except ConnectionError:
                break
        # libevent reads a coarse clock, so its timeouts can end slightly early.
        assert_greater_than_or_equal(time.monotonic() - start, RPCSERVERTIMEOUT - 0.1)
        sock.close()

    def post_request(self, authpair, method):
        body = f'{{"method": "{method}"}}'
        return f'POST / HTTP/1.1\r\nAuthorization: Basic {str_to_b64str(authpair)}\r\nContent-Length: {len(body)}\r\n\r\n{body}'.encode()

    def check_pipelined_request_timeout(self, url, authpair):
        self.log.info("Check the deadline of a request whose first bytes arrive with the previous request")
        sock = socket.create_connection((url.hostname, url.port))
        unfinished = f'GET /{"x" * 1000} HTTP/1.1\r\n\r\n'.encode()
        sock.sendall(self.post_request(authpair, "getbestblockhash") + unfinished[:10])
        response = http.client.HTTPResponse(sock)
        response.begin()
        assert b'"error":null' in response.read()
        # The node can receive the rest of the second request from now on,
        # so its deadline doesn't wait for the next bytes.
        start = time.monotonic()
        time.sleep(RPCSERVERTIMEOUT * 0.75)
        self.send_until_disconnected(sock, unfinished[10:], RPCSERVERTIMEOUT / 4, start)
        assert time.monotonic() - start < RPCSERVERTIMEOUT * 1.5

    def check_request_completed_after_deadline(self, url, authpair):
        self.log.info("Check that a request that is completed after its deadline is not handled")
        sock = socket.create_connection((url.hostname, url.port))
        request = self.post_request(authpair, "getbestblockhash")
        sock.sendall(request[:-1])
        time.sleep(RPCSERVERTIMEOUT / 4)
        # Keep the node from running until the deadline has passed, so that it
        # finds the last byte of the request and the passed deadline together.
        process = self.nodes[2].process
        process.send_signal(signal.SIGSTOP)
        try:
            time.sleep(RPCSERVERTIMEOUT)
            sock.sendall(request[-1:])
        finally:
            process.send_signal(signal.SIGCONT)
        sock.settimeout(self.rpc_timeout)
        try:
            response = sock.recv(1024)
        except ConnectionError:
            response = b""
        assert response == b"" or response.startswith(b"HTTP/1.1 408"), response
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
