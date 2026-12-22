// Copyright (c) 2026 The Bitcoin Purity developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <addresstype.h>
#include <bench/bench.h>
#include <consensus/amount.h>
#include <crypto/mldsa65.h>
#include <crypto/sha256.h>
#include <policy/policy.h>
#include <primitives/transaction.h>
#include <script/interpreter.h>
#include <script/script.h>
#include <script/script_error.h>
#include <uint256.h>

#include <cassert>
#include <vector>

namespace {

constexpr CAmount AMOUNT{50'000};
constexpr unsigned int FLAGS{MANDATORY_SCRIPT_VERIFY_FLAGS | REDUCED_DATA_MANDATORY_VERIFY_FLAGS | SCRIPT_VERIFY_PQC};

struct KeyPair {
    std::vector<unsigned char> pubkey, seckey;
    KeyPair()
    {
        const bool ok{MLDSA65KeyGen(std::vector<unsigned char>(MLDSA65_SEED_SIZE, 1), pubkey, seckey)};
        assert(ok);
    }
};

//! `prefix` followed by OP_DUP OP_SHA256 <hash> OP_EQUALVERIFY OP_CHECKSIG.
CScript WitnessScript(const KeyPair& key, CScript prefix = {})
{
    std::vector<unsigned char> hash(CSHA256::OUTPUT_SIZE);
    CSHA256().Write(key.pubkey.data(), key.pubkey.size()).Finalize(hash.data());
    return prefix << OP_DUP << OP_SHA256 << hash << OP_EQUALVERIFY << OP_CHECKSIG;
}

//! Benchmark the validation of an input spending a native P2WSH output with one ML-DSA-65 check.
void VerifySpend(benchmark::Bench& bench, const CScript& prefix)
{
    const KeyPair key;
    const CScript witness_script{WitnessScript(key, prefix)};
    const CScript script_pubkey{GetScriptForDestination(WitnessV0ScriptHash(witness_script))};

    CMutableTransaction tx;
    tx.vin.resize(1);
    tx.vin[0].prevout = COutPoint{Txid::FromUint256(uint256::ONE), 0};
    tx.vout.emplace_back(AMOUNT - 1000, CScript() << OP_1);

    std::vector<unsigned char> sig;
    const bool ok{MLDSA65Sign(key.seckey, SignatureHash(witness_script, tx, 0, SIGHASH_ALL, AMOUNT, SigVersion::WITNESS_V0), sig)};
    assert(ok);
    sig.push_back(SIGHASH_ALL);
    tx.vin[0].scriptWitness.stack = {sig, key.pubkey, ToByteVector(witness_script)};

    bench.minEpochIterations(10).run([&] {
        ScriptError err;
        const bool success{VerifyScript({}, script_pubkey, &tx.vin[0].scriptWitness, FLAGS,
                                        MutableTransactionSignatureChecker(&tx, 0, AMOUNT, MissingDataBehavior::ASSERT_FAIL), &err)};
        assert(success && err == SCRIPT_ERR_OK);
    });
}

} // namespace

static void MLDSA65VerifySignature(benchmark::Bench& bench)
{
    const KeyPair key;
    const std::vector<unsigned char> message(32, 7);
    std::vector<unsigned char> sig;
    const bool ok{MLDSA65Sign(key.seckey, message, sig)};
    assert(ok);
    bench.run([&] {
        const bool valid{MLDSA65Verify(key.pubkey, message, sig)};
        assert(valid);
    });
}

static void MLDSA65VerifyScript(benchmark::Bench& bench)
{
    VerifySpend(bench, {});
}

// The largest stack a valid script can build out of the oversized pair within
// the limit on executed opcodes: 232 copies, about 660 kB, dropped again
// before the check.
static void MLDSA65VerifyScriptStackCopies(benchmark::Bench& bench)
{
    CScript prefix;
    prefix << OP_OVER;
    for (int i{0}; i < 77; ++i) prefix << OP_3DUP;
    for (int i{0}; i < 116; ++i) prefix << OP_2DROP;
    VerifySpend(bench, prefix);
}

BENCHMARK(MLDSA65VerifySignature, benchmark::PriorityLevel::HIGH);
BENCHMARK(MLDSA65VerifyScript, benchmark::PriorityLevel::HIGH);
BENCHMARK(MLDSA65VerifyScriptStackCopies, benchmark::PriorityLevel::HIGH);
