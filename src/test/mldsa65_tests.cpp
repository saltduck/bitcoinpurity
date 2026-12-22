// Copyright (c) 2026 The Bitcoin Purity developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <crypto/mldsa65.h>
#include <test/data/mldsa65_sigver.json.h>
#include <test/util/json.h>
#include <test/util/setup_common.h>
#include <util/strencodings.h>

#include <boost/test/unit_test.hpp>
#include <univalue.h>

#include <vector>

BOOST_FIXTURE_TEST_SUITE(mldsa65_tests, BasicTestingSetup)

// NIST ACVP-Server ML-DSA-sigVer-FIPS204 (commit 3adf083), the ML-DSA-65 group
// with the external interface in pure mode. Each entry is
// [public key, message, context, signature, expected result, reason].
BOOST_AUTO_TEST_CASE(acvp_sigver)
{
    const UniValue tests{read_json(json_tests::mldsa65_sigver)};
    BOOST_REQUIRE_EQUAL(tests.size(), 15U);
    size_t valid{0};
    for (size_t i{0}; i < tests.size(); ++i) {
        const UniValue& test{tests[i]};
        const auto pubkey{ParseHex(test[0].get_str())};
        const auto message{ParseHex(test[1].get_str())};
        const auto context{ParseHex(test[2].get_str())};
        const auto signature{ParseHex(test[3].get_str())};
        const bool expected{test[4].get_bool()};
        valid += expected;
        BOOST_CHECK_MESSAGE(MLDSA65Verify(pubkey, message, signature, context) == expected,
                            "vector " << i << ": " << test[5].get_str());
    }
    BOOST_CHECK_EQUAL(valid, 3U);
}

BOOST_AUTO_TEST_CASE(sign_and_verify)
{
    const std::vector<unsigned char> seed(MLDSA65_SEED_SIZE, 0x42);
    std::vector<unsigned char> pubkey, seckey;
    BOOST_REQUIRE(MLDSA65KeyGen(seed, pubkey, seckey));
    BOOST_CHECK_EQUAL(pubkey.size(), MLDSA65_PUBKEY_SIZE);
    BOOST_CHECK_EQUAL(seckey.size(), MLDSA65_SECKEY_SIZE);

    // Key generation is a function of the seed.
    std::vector<unsigned char> pubkey2, seckey2;
    BOOST_REQUIRE(MLDSA65KeyGen(seed, pubkey2, seckey2));
    BOOST_CHECK(pubkey == pubkey2);
    BOOST_CHECK(seckey == seckey2);

    const std::vector<unsigned char> message(32, 0x07);
    std::vector<unsigned char> signature;
    BOOST_REQUIRE(MLDSA65Sign(seckey, message, signature));
    BOOST_CHECK_EQUAL(signature.size(), MLDSA65_SIGNATURE_SIZE);
    BOOST_CHECK(MLDSA65Verify(pubkey, message, signature));

    // Signing is deterministic.
    std::vector<unsigned char> signature2;
    BOOST_REQUIRE(MLDSA65Sign(seckey, message, signature2));
    BOOST_CHECK(signature == signature2);

    // A different message, context, key or signature does not verify.
    std::vector<unsigned char> other_message{message};
    other_message[0] ^= 1;
    BOOST_CHECK(!MLDSA65Verify(pubkey, other_message, signature));
    const std::vector<unsigned char> context{0x01};
    BOOST_CHECK(!MLDSA65Verify(pubkey, message, signature, context));
    std::vector<unsigned char> other_pubkey{pubkey};
    other_pubkey[100] ^= 1;
    BOOST_CHECK(!MLDSA65Verify(other_pubkey, message, signature));
    std::vector<unsigned char> other_signature{signature};
    other_signature[100] ^= 1;
    BOOST_CHECK(!MLDSA65Verify(pubkey, message, other_signature));
}

BOOST_AUTO_TEST_CASE(wrong_sizes)
{
    const std::vector<unsigned char> seed(MLDSA65_SEED_SIZE, 0x42);
    std::vector<unsigned char> pubkey, seckey, signature;
    BOOST_REQUIRE(MLDSA65KeyGen(seed, pubkey, seckey));
    const std::vector<unsigned char> message(32, 0x07);
    BOOST_REQUIRE(MLDSA65Sign(seckey, message, signature));

    std::vector<unsigned char> short_pubkey{pubkey.begin(), pubkey.end() - 1};
    std::vector<unsigned char> long_signature{signature};
    long_signature.push_back(0);
    BOOST_CHECK(!MLDSA65Verify(short_pubkey, message, signature));
    BOOST_CHECK(!MLDSA65Verify(pubkey, message, long_signature));
    BOOST_CHECK(!MLDSA65Verify(pubkey, message, {}));
    const std::vector<unsigned char> long_context(256, 0);
    BOOST_CHECK(!MLDSA65Verify(pubkey, message, signature, long_context));

    std::vector<unsigned char> out;
    BOOST_CHECK(!MLDSA65KeyGen(std::vector<unsigned char>(31, 0), out, out));
    BOOST_CHECK(!MLDSA65Sign(std::vector<unsigned char>(seckey.begin(), seckey.end() - 1), message, out));
}

// The verifier handles arbitrary bytes of the right sizes, and a valid
// signature stops verifying when any single byte of it, of the key or of the
// message changes.
BOOST_AUTO_TEST_CASE(arbitrary_and_mutated_inputs)
{
    const std::vector<unsigned char> message{m_rng.randbytes<unsigned char>(32)};
    for (int i{0}; i < 100; ++i) {
        const auto pubkey{m_rng.randbytes<unsigned char>(MLDSA65_PUBKEY_SIZE)};
        const auto signature{m_rng.randbytes<unsigned char>(MLDSA65_SIGNATURE_SIZE)};
        BOOST_CHECK(!MLDSA65Verify(pubkey, message, signature));
    }

    std::vector<unsigned char> pubkey, seckey, signature;
    BOOST_REQUIRE(MLDSA65KeyGen(m_rng.randbytes<unsigned char>(MLDSA65_SEED_SIZE), pubkey, seckey));
    BOOST_REQUIRE(MLDSA65Sign(seckey, message, signature));
    BOOST_REQUIRE(MLDSA65Verify(pubkey, message, signature));
    for (int i{0}; i < 100; ++i) {
        auto mutated_signature{signature};
        mutated_signature[m_rng.randrange(mutated_signature.size())] ^= 1 << m_rng.randrange(8);
        BOOST_CHECK(!MLDSA65Verify(pubkey, message, mutated_signature));
        auto mutated_pubkey{pubkey};
        mutated_pubkey[m_rng.randrange(mutated_pubkey.size())] ^= 1 << m_rng.randrange(8);
        BOOST_CHECK(!MLDSA65Verify(mutated_pubkey, message, signature));
        auto mutated_message{message};
        mutated_message[m_rng.randrange(mutated_message.size())] ^= 1 << m_rng.randrange(8);
        BOOST_CHECK(!MLDSA65Verify(pubkey, mutated_message, signature));
    }
}

BOOST_AUTO_TEST_SUITE_END()
