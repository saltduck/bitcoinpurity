// Copyright (c) 2026 The Bitcoin Purity developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <crypto/mldsa65.h>
#include <test/fuzz/FuzzedDataProvider.h>
#include <test/fuzz/fuzz.h>
#include <test/fuzz/util.h>

#include <cassert>
#include <vector>

FUZZ_TARGET(mldsa65)
{
    FuzzedDataProvider provider{buffer.data(), buffer.size()};

    // Signatures made by the library verify.
    const auto seed{ConsumeFixedLengthByteVector(provider, MLDSA65_SEED_SIZE)};
    const auto message{ConsumeRandomLengthByteVector(provider, 64)};
    const auto context{ConsumeRandomLengthByteVector(provider, 300)};
    std::vector<unsigned char> pubkey, seckey, signature;
    assert(MLDSA65KeyGen(seed, pubkey, seckey));
    if (MLDSA65Sign(seckey, message, signature, context)) {
        assert(context.size() <= 255);
        assert(MLDSA65Verify(pubkey, message, signature, context));
    } else {
        assert(context.size() > 255);
    }

    // Arbitrary keys and signatures are handled, and the result is a function of the input.
    const auto fuzzed_pubkey{ConsumeRandomLengthByteVector(provider, MLDSA65_PUBKEY_SIZE + 1)};
    const auto fuzzed_signature{ConsumeRandomLengthByteVector(provider, MLDSA65_SIGNATURE_SIZE + 1)};
    const bool valid{MLDSA65Verify(fuzzed_pubkey, message, fuzzed_signature, context)};
    assert(valid == MLDSA65Verify(fuzzed_pubkey, message, fuzzed_signature, context));
    if (fuzzed_pubkey.size() != MLDSA65_PUBKEY_SIZE || fuzzed_signature.size() != MLDSA65_SIGNATURE_SIZE) assert(!valid);
}
