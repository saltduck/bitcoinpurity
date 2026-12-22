#!/usr/bin/env python3
# Copyright (c) 2017-2024 The Bitcoin Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Framework unit tests

Unit tests for the test framework.
"""

from argparse import Namespace
import sys
import unittest
from unittest.mock import Mock, patch

from test_framework.test_framework import (
    BitcoinTestFramework,
    TEST_EXIT_PASSED,
    TEST_EXIT_FAILED,
    TestStatus,
)

# List of framework modules containing unit tests. Should be kept in sync with
# the output of `git grep unittest.TestCase ./test/functional/test_framework`
TEST_FRAMEWORK_MODULES = [
    "address",
    "crypto.bip324_cipher",
    "blocktools",
    "crypto.chacha20",
    "crypto.ellswift",
    "key",
    "messages",
    "crypto.mldsa",
    "crypto.muhash",
    "crypto.poly1305",
    "crypto.ripemd160",
    "crypto.secp256k1",
    "script",
    "script_util",
    "segwit_addr",
    "wallet_util",
]


class TestFrameworkCleanup(unittest.TestCase):
    def setUp(self):
        self.framework = BitcoinTestFramework.__new__(BitcoinTestFramework)
        self.framework.success = TestStatus.PASSED
        self.framework.options = Namespace(nocleanup=False, perf=False, tmpdir="test-dir", timeout_factor=1)
        self.framework.nodes = []
        self.framework.log = Mock(handlers=[])
        self.framework.network_thread = Mock()
        self.sharing_violation = PermissionError("file is in use")
        self.sharing_violation.winerror = 32

    def test_retry_sharing_violation(self):
        with patch("shutil.rmtree", side_effect=[self.sharing_violation, None]) as remove, patch("time.sleep"):
            self.assertEqual(self.framework.shutdown(), TEST_EXIT_PASSED)
            self.assertEqual(remove.call_count, 2)

    def test_unrelated_permission_error(self):
        error = PermissionError("access denied")
        error.winerror = 5
        with patch("shutil.rmtree", side_effect=error) as remove, self.assertRaises(PermissionError):
            self.framework.shutdown()
        self.assertEqual(remove.call_count, 1)

    def test_persistent_sharing_violation(self):
        with (
            patch("shutil.rmtree", side_effect=self.sharing_violation) as remove,
            patch("time.monotonic", side_effect=[0, 1, 11]),
            patch("time.sleep"),
            self.assertRaises(PermissionError),
        ):
            self.framework.shutdown()
        self.assertEqual(remove.call_count, 2)


def run_unit_tests():
    test_framework_tests = unittest.TestLoader().loadTestsFromTestCase(TestFrameworkCleanup)
    for module in TEST_FRAMEWORK_MODULES:
        test_framework_tests.addTest(
            unittest.TestLoader().loadTestsFromName(f"test_framework.{module}")
        )
    result = unittest.TextTestRunner(stream=sys.stdout, verbosity=1, failfast=True).run(
        test_framework_tests
    )
    if not result.wasSuccessful():
        sys.exit(TEST_EXIT_FAILED)
    sys.exit(TEST_EXIT_PASSED)


if __name__ == "__main__":
    run_unit_tests()

