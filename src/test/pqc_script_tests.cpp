// Copyright (c) 2026 The Bitcoin Purity developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

// Script rules for ML-DSA-65 signature checks, doc/purity-pqc-consensus.md.
// The comment on each test names the tests of that document's test plan.

#include <addresstype.h>
#include <coins.h>
#include <crypto/mldsa65.h>
#include <crypto/sha256.h>
#include <hash.h>
#include <key.h>
#include <policy/policy.h>
#include <policy/settings.h>
#include <primitives/transaction.h>
#include <script/interpreter.h>
#include <script/script.h>
#include <script/script_error.h>
#include <script/sigcache.h>
#include <script/signingprovider.h>
#include <serialize.h>
#include <test/util/setup_common.h>

#include <boost/test/unit_test.hpp>

#include <set>
#include <string>
#include <utility>
#include <vector>

namespace {

using valtype = std::vector<unsigned char>;

constexpr CAmount AMOUNT{50'000};
//! Consensus flags after Purity activation, without and with ML-DSA-65 checks.
constexpr unsigned int BASE_FLAGS{MANDATORY_SCRIPT_VERIFY_FLAGS | REDUCED_DATA_MANDATORY_VERIFY_FLAGS};
constexpr unsigned int PQC_FLAGS{BASE_FLAGS | SCRIPT_VERIFY_PQC};
//! Serialized size of a public key and a signature element in a witness.
constexpr size_t PAIR_SIZE{5268};

struct PQCKey {
    valtype pubkey, seckey, hash;
    explicit PQCKey(unsigned char seed_byte) : hash(CSHA256::OUTPUT_SIZE)
    {
        BOOST_REQUIRE(MLDSA65KeyGen(valtype(MLDSA65_SEED_SIZE, seed_byte), pubkey, seckey));
        CSHA256().Write(pubkey.data(), pubkey.size()).Finalize(hash.data());
    }
};

//! Keys 0..33, generated once.
const std::vector<PQCKey>& Keys()
{
    static const std::vector<PQCKey> keys{[] {
        std::vector<PQCKey> result;
        for (unsigned char i{0}; i < 34; ++i) result.emplace_back(i + 1);
        return result;
    }()};
    return keys;
}

//! T1: <hash> OP_CHECKSIG
CScript SingleScript(const PQCKey& key)
{
    return CScript() << key.hash << OP_CHECKSIG;
}

//! T2: ECDSA in the IF branch, ML-DSA-65 in the ELSE branch.
CScript DualPathScript(const CPubKey& ec, const PQCKey& pq)
{
    return CScript() << OP_IF
                     << OP_DUP << OP_HASH160 << ToByteVector(ec.GetID()) << OP_EQUALVERIFY << OP_CHECKSIG
                     << OP_ELSE
                     << pq.hash << OP_CHECKSIG
                     << OP_ENDIF;
}

//! T3: M of the first n keys, counting signers on the altstack.
CScript MultisigScript(size_t n, int64_t m)
{
    CScript script;
    script << OP_0 << OP_TOALTSTACK;
    for (size_t i{0}; i < n; ++i) {
        script << OP_IF << Keys()[i].hash << OP_CHECKSIGVERIFY << OP_FROMALTSTACK << OP_1ADD << OP_TOALTSTACK << OP_ENDIF;
    }
    return script << OP_FROMALTSTACK << m << OP_NUMEQUAL;
}

//! The alternative of the design brief: a result per key on the altstack, summed at the end.
CScript MultisigSumScript(size_t n, int64_t m)
{
    CScript script;
    for (size_t i{0}; i < n; ++i) {
        script << OP_IF << Keys()[i].hash << OP_CHECKSIGVERIFY << OP_1 << OP_ELSE << OP_0 << OP_ENDIF << OP_TOALTSTACK;
    }
    script << OP_FROMALTSTACK;
    for (size_t i{1}; i < n; ++i) script << OP_FROMALTSTACK << OP_ADD;
    return script << m << OP_NUMEQUAL;
}

CScript P2WSH(const CScript& witness_script)
{
    return GetScriptForDestination(WitnessV0ScriptHash(witness_script));
}

CMutableTransaction SpendTx()
{
    CMutableTransaction tx;
    tx.version = 2;
    tx.vin.resize(1);
    tx.vin[0].prevout = COutPoint{Txid::FromUint256(uint256::ONE), 0};
    tx.vout.resize(2);
    tx.vout[0] = CTxOut{20'000, CScript() << OP_1};
    tx.vout[1] = CTxOut{20'000, CScript() << OP_2};
    return tx;
}

valtype SignPQC(const PQCKey& key, const CScript& script_code, const CMutableTransaction& tx, int hash_type = SIGHASH_ALL, CAmount amount = AMOUNT)
{
    const uint256 hash{SignatureHash(script_code, tx, 0, hash_type, amount, SigVersion::WITNESS_V0)};
    valtype sig;
    BOOST_REQUIRE(MLDSA65Sign(key.seckey, hash, sig));
    sig.push_back(static_cast<unsigned char>(hash_type));
    return sig;
}

valtype SignEC(const CKey& key, const CScript& script_code, const CMutableTransaction& tx)
{
    const uint256 hash{SignatureHash(script_code, tx, 0, SIGHASH_ALL, AMOUNT, SigVersion::WITNESS_V0)};
    valtype sig;
    BOOST_REQUIRE(key.Sign(hash, sig));
    sig.push_back(SIGHASH_ALL);
    return sig;
}

//! Witness stack of a multisignature spend, without the witnessScript: from
//! the last key to the first, a signer gives signature, key and 01, others an empty element.
std::vector<valtype> MultisigStack(size_t n, const std::set<size_t>& signers, const CScript& script, const CMutableTransaction& tx)
{
    std::vector<valtype> stack;
    for (size_t i{n}; i > 0; --i) {
        const size_t key{i - 1};
        if (signers.contains(key)) {
            stack.push_back(SignPQC(Keys()[key], script, tx));
            stack.push_back(Keys()[key].pubkey);
            stack.push_back({1});
        } else {
            stack.emplace_back();
        }
    }
    return stack;
}

ScriptError Verify(const CScript& script_pubkey, const CScript& script_sig, const std::vector<valtype>& witness_stack, const CMutableTransaction& tx, unsigned int flags)
{
    CScriptWitness witness;
    witness.stack = witness_stack;
    ScriptError err;
    const bool ok{VerifyScript(script_sig, script_pubkey, &witness, flags, MutableTransactionSignatureChecker(&tx, 0, AMOUNT, MissingDataBehavior::ASSERT_FAIL), &err)};
    BOOST_CHECK_EQUAL(ok, err == SCRIPT_ERR_OK);
    return err;
}

//! Spend a native P2WSH output. `stack` is the witness stack without the witnessScript.
ScriptError VerifyP2WSH(const CScript& witness_script, std::vector<valtype> stack, const CMutableTransaction& tx, unsigned int flags = PQC_FLAGS)
{
    stack.push_back(ToByteVector(witness_script));
    return Verify(P2WSH(witness_script), {}, stack, tx, flags);
}

} // namespace

BOOST_FIXTURE_TEST_SUITE(pqc_script_tests, BasicTestingSetup)

// TT1, TT2
BOOST_AUTO_TEST_CASE(single_and_dual_path)
{
    const PQCKey& pq{Keys()[0]};
    const CKey ec{GenerateRandomKey()};
    const auto tx{SpendTx()};

    const CScript single{SingleScript(pq)};
    BOOST_CHECK_EQUAL(single.size(), 34U);
    const std::vector<valtype> single_stack{SignPQC(pq, single, tx), pq.pubkey};
    BOOST_CHECK_EQUAL(VerifyP2WSH(single, single_stack, tx), SCRIPT_ERR_OK);
    BOOST_CHECK_EQUAL(VerifyP2WSH(single, single_stack, tx, STANDARD_SCRIPT_VERIFY_FLAGS | SCRIPT_VERIFY_PQC), SCRIPT_ERR_OK);
    // Without the flag the elements are simply too large.
    BOOST_CHECK_EQUAL(VerifyP2WSH(single, single_stack, tx, BASE_FLAGS), SCRIPT_ERR_PUSH_SIZE);
    BOOST_CHECK_EQUAL(VerifyP2WSH(single, single_stack, tx, STANDARD_SCRIPT_VERIFY_FLAGS), SCRIPT_ERR_PUSH_SIZE);
    // An extra witness element is left on the stack.
    BOOST_CHECK_EQUAL(VerifyP2WSH(single, {{1}, single_stack[0], single_stack[1]}, tx), SCRIPT_ERR_CLEANSTACK);

    const CScript dual{DualPathScript(ec.GetPubKey(), pq)};
    BOOST_CHECK_EQUAL(dual.size(), 62U);
    const std::vector<valtype> pq_branch{SignPQC(pq, dual, tx), pq.pubkey, {}};
    BOOST_CHECK_EQUAL(VerifyP2WSH(dual, pq_branch, tx), SCRIPT_ERR_OK);
    BOOST_CHECK_EQUAL(VerifyP2WSH(dual, pq_branch, tx, STANDARD_SCRIPT_VERIFY_FLAGS | SCRIPT_VERIFY_PQC), SCRIPT_ERR_OK);
    BOOST_CHECK_EQUAL(VerifyP2WSH(dual, pq_branch, tx, BASE_FLAGS), SCRIPT_ERR_PUSH_SIZE);
    // The EC branch does not depend on the flag.
    const std::vector<valtype> ec_branch{SignEC(ec, dual, tx), ToByteVector(ec.GetPubKey()), {1}};
    for (const unsigned int flags : {BASE_FLAGS, PQC_FLAGS, STANDARD_SCRIPT_VERIFY_FLAGS, STANDARD_SCRIPT_VERIFY_FLAGS | SCRIPT_VERIFY_PQC}) {
        BOOST_CHECK_EQUAL(VerifyP2WSH(dual, ec_branch, tx, flags), SCRIPT_ERR_OK);
    }
    // Without the rules the other branch cannot succeed: 32 bytes are not an ECDSA public key.
    BOOST_CHECK_EQUAL(VerifyP2WSH(dual, {{}, {}}, tx, BASE_FLAGS), SCRIPT_ERR_EVAL_FALSE);
    BOOST_CHECK_EQUAL(VerifyP2WSH(dual, {{}, {}}, tx), SCRIPT_ERR_EVAL_FALSE);
}

// TT3, TR1
BOOST_AUTO_TEST_CASE(multisig)
{
    const auto tx{SpendTx()};
    const std::vector<std::pair<size_t, size_t>> combinations{{1, 1}, {1, 2}, {2, 2}, {2, 3}, {3, 5}, {4, 7}, {5, 9}, {7, 10}, {10, 15}, {15, 15}, {15, 20}, {20, 20}};
    for (const auto& [m, n] : combinations) {
        const CScript script{MultisigScript(n, m)};
        BOOST_CHECK_EQUAL(script.size(), 39 * n + (m > 16 ? 6 : 5));
        BOOST_CHECK_EQUAL(script.GetSigOpCount(true), n);

        // The first m keys, the last m keys, and keys spread over the range.
        std::set<size_t> first, last, spread;
        for (size_t i{0}; i < m; ++i) {
            first.insert(i);
            last.insert(n - 1 - i);
            spread.insert(i * n / m);
        }
        for (const auto& signers : {first, last, spread}) {
            BOOST_CHECK_EQUAL(VerifyP2WSH(script, MultisigStack(n, signers, script, tx), tx), SCRIPT_ERR_OK);
        }
        // One signer too few, and one too many.
        std::set<size_t> fewer{first};
        fewer.erase(fewer.begin());
        BOOST_CHECK_EQUAL(VerifyP2WSH(script, MultisigStack(n, fewer, script, tx), tx), SCRIPT_ERR_EVAL_FALSE);
        if (m < n) {
            std::set<size_t> more{first};
            more.insert(m);
            BOOST_CHECK_EQUAL(VerifyP2WSH(script, MultisigStack(n, more, script, tx), tx), SCRIPT_ERR_EVAL_FALSE);
        }
    }

    const CScript script{MultisigScript(3, 2)};
    std::vector<valtype> stack{MultisigStack(3, {0, 2}, script, tx)};
    // An extra element.
    std::vector<valtype> extra{stack};
    extra.insert(extra.begin(), valtype{1});
    BOOST_CHECK_EQUAL(VerifyP2WSH(script, extra, tx), SCRIPT_ERR_CLEANSTACK);
    // A signer in the position of another key: bottom to top the stack is sig2 pk2 01 <> sig0 pk0 01.
    std::vector<valtype> misplaced{stack[4], stack[5], stack[6], stack[3], stack[0], stack[1], stack[2]};
    BOOST_CHECK_EQUAL(VerifyP2WSH(script, misplaced, tx), SCRIPT_ERR_PQC_PUBKEY);
    // The signature of another key.
    std::vector<valtype> swapped{stack};
    std::swap(swapped[0], swapped[4]);
    BOOST_CHECK_EQUAL(VerifyP2WSH(script, swapped, tx), SCRIPT_ERR_PQC_SIG);

    // The alternative script behaves the same.
    const CScript sum{MultisigSumScript(5, 3)};
    BOOST_CHECK_EQUAL(sum.size(), 42U * 5 + 1);
    BOOST_CHECK_EQUAL(VerifyP2WSH(sum, MultisigStack(5, {0, 2, 4}, sum, tx), tx), SCRIPT_ERR_OK);
    BOOST_CHECK_EQUAL(VerifyP2WSH(sum, MultisigStack(5, {0, 2}, sum, tx), tx), SCRIPT_ERR_EVAL_FALSE);

    // The opcode limit allows 33 keys.
    const CScript largest{MultisigScript(33, 1)};
    BOOST_CHECK_EQUAL(VerifyP2WSH(largest, MultisigStack(33, {32}, largest, tx), tx), SCRIPT_ERR_OK);
    const CScript too_large{MultisigScript(34, 1)};
    BOOST_CHECK_EQUAL(VerifyP2WSH(too_large, MultisigStack(34, {33}, too_large, tx), tx), SCRIPT_ERR_OP_COUNT);

    BOOST_CHECK_EQUAL(SingleScript(Keys()[0]).GetSigOpCount(true), 1U);
    BOOST_CHECK_EQUAL(DualPathScript(GenerateRandomKey().GetPubKey(), Keys()[0]).GetSigOpCount(true), 2U);
}

// TW1
BOOST_AUTO_TEST_CASE(oversized_elements)
{
    const PQCKey& pq{Keys()[0]};
    const auto tx{SpendTx()};
    const CScript script{SingleScript(pq)};
    const valtype sig{SignPQC(pq, script, tx)};
    const CScript drop_one{CScript() << OP_DROP << OP_1};
    const CScript drop_two{CScript() << OP_2DROP << OP_1};

    // A public key or a signature alone, and unequal numbers.
    BOOST_CHECK_EQUAL(VerifyP2WSH(drop_one, {pq.pubkey}, tx), SCRIPT_ERR_PQC_OBJECTS);
    BOOST_CHECK_EQUAL(VerifyP2WSH(drop_one, {sig}, tx), SCRIPT_ERR_PQC_OBJECTS);
    BOOST_CHECK_EQUAL(VerifyP2WSH(drop_one, {sig, pq.pubkey, pq.pubkey}, tx), SCRIPT_ERR_PQC_OBJECTS);
    BOOST_CHECK_EQUAL(VerifyP2WSH(drop_one, {sig, pq.pubkey, sig}, tx), SCRIPT_ERR_PQC_OBJECTS);
    BOOST_CHECK_EQUAL(VerifyP2WSH(drop_two, {pq.pubkey, pq.pubkey}, tx), SCRIPT_ERR_PQC_OBJECTS);
    // The pair plus an oversized element of another length.
    BOOST_CHECK_EQUAL(VerifyP2WSH(script, {valtype(600), sig, pq.pubkey}, tx), SCRIPT_ERR_PUSH_SIZE);
    // Neighbouring lengths get no exemption.
    for (const size_t size : {MLDSA65_PUBKEY_SIZE - 1, MLDSA65_PUBKEY_SIZE + 1, MLDSA65_SIGNATURE_SIZE, MLDSA65_SIGNATURE_SIZE + 2}) {
        BOOST_CHECK_EQUAL(VerifyP2WSH(drop_one, {valtype(size)}, tx), SCRIPT_ERR_PUSH_SIZE);
    }
    // A push inside the witnessScript is not exempt.
    const CScript embedded{CScript() << pq.pubkey << OP_DROP << OP_1};
    BOOST_CHECK_EQUAL(VerifyP2WSH(embedded, {}, tx), SCRIPT_ERR_PUSH_SIZE);

    // Two and twenty pairs.
    for (const size_t k : {size_t{2}, size_t{20}}) {
        const CScript all{MultisigScript(k, k)};
        std::set<size_t> signers;
        for (size_t i{0}; i < k; ++i) signers.insert(i);
        BOOST_CHECK_EQUAL(VerifyP2WSH(all, MultisigStack(k, signers, all, tx), tx), SCRIPT_ERR_OK);
    }
}

// TW2
BOOST_AUTO_TEST_CASE(check_count)
{
    const PQCKey& pq{Keys()[0]};
    const auto tx{SpendTx()};

    // A pair that no check uses.
    const CScript unused{CScript() << OP_2DROP << OP_1};
    BOOST_CHECK_EQUAL(VerifyP2WSH(unused, {SignPQC(pq, unused, tx), pq.pubkey}, tx), SCRIPT_ERR_PQC_COUNT);
    // A junk pair, dropped by the script, next to a pair that is checked.
    const CScript drop_then_check{CScript() << OP_2DROP << pq.hash << OP_CHECKSIG};
    BOOST_CHECK_EQUAL(VerifyP2WSH(drop_then_check, {SignPQC(pq, drop_then_check, tx), pq.pubkey, valtype(MLDSA65_SIGNATURE_SIZE + 1), valtype(MLDSA65_PUBKEY_SIZE)}, tx),
                      SCRIPT_ERR_PQC_COUNT);
    // More checks than pairs.
    const CScript twice{CScript() << OP_2DUP << pq.hash << OP_CHECKSIGVERIFY << pq.hash << OP_CHECKSIG};
    BOOST_CHECK_EQUAL(VerifyP2WSH(twice, {SignPQC(pq, twice, tx), pq.pubkey}, tx), SCRIPT_ERR_PQC_COUNT);
}

// TW3
BOOST_AUTO_TEST_CASE(distinct_checks)
{
    const PQCKey& a{Keys()[0]};
    const PQCKey& b{Keys()[1]};
    const auto tx{SpendTx()};

    // Two different signatures of one key cannot count as two signers.
    const CScript same_key{CScript() << a.hash << OP_CHECKSIGVERIFY << a.hash << OP_CHECKSIG};
    BOOST_CHECK_EQUAL(VerifyP2WSH(same_key, {SignPQC(a, same_key, tx, SIGHASH_NONE), a.pubkey, SignPQC(a, same_key, tx, SIGHASH_ALL), a.pubkey}, tx),
                      SCRIPT_ERR_PQC_DUPLICATE);
    // One signature element cannot serve two checks.
    const CScript two_keys{CScript() << a.hash << OP_CHECKSIGVERIFY << b.hash << OP_CHECKSIG};
    const valtype sig_a{SignPQC(a, two_keys, tx)};
    BOOST_CHECK_EQUAL(VerifyP2WSH(two_keys, {sig_a, b.pubkey, sig_a, a.pubkey}, tx), SCRIPT_ERR_PQC_DUPLICATE);
    // Two keys with their own signatures.
    BOOST_CHECK_EQUAL(VerifyP2WSH(two_keys, {SignPQC(b, two_keys, tx), b.pubkey, sig_a, a.pubkey}, tx), SCRIPT_ERR_OK);
}

// TW4
BOOST_AUTO_TEST_CASE(minimal_conditional)
{
    const PQCKey& pq{Keys()[0]};
    const CKey ec{GenerateRandomKey()};
    const auto tx{SpendTx()};
    const CScript dual{DualPathScript(ec.GetPubKey(), pq)};
    const valtype sig{SignPQC(pq, dual, tx)};

    // With a pair in the witness the argument has to be empty or 01.
    BOOST_CHECK_EQUAL(VerifyP2WSH(dual, {sig, pq.pubkey, {}}, tx), SCRIPT_ERR_OK);
    for (const valtype& selector : {valtype{0}, valtype{0x80}, valtype{0, 0}}) {
        BOOST_CHECK_EQUAL(VerifyP2WSH(dual, {sig, pq.pubkey, selector}, tx), SCRIPT_ERR_MINIMALIF);
    }
    const CScript multisig{MultisigScript(2, 1)};
    std::vector<valtype> stack{MultisigStack(2, {0}, multisig, tx)};
    BOOST_CHECK_EQUAL(VerifyP2WSH(multisig, stack, tx), SCRIPT_ERR_OK);
    for (const valtype& selector : {valtype{2}, valtype{1, 0}, valtype{0x81}}) {
        stack.back() = selector;
        BOOST_CHECK_EQUAL(VerifyP2WSH(multisig, stack, tx), SCRIPT_ERR_MINIMALIF);
    }

    // Without a pair the consensus rule is unchanged: any true value selects the EC branch.
    const std::vector<valtype> ec_branch{SignEC(ec, dual, tx), ToByteVector(ec.GetPubKey()), {2}};
    BOOST_CHECK_EQUAL(VerifyP2WSH(dual, ec_branch, tx, BASE_FLAGS), SCRIPT_ERR_OK);
    BOOST_CHECK_EQUAL(VerifyP2WSH(dual, ec_branch, tx), SCRIPT_ERR_OK);
    BOOST_CHECK_EQUAL(VerifyP2WSH(dual, ec_branch, tx, STANDARD_SCRIPT_VERIFY_FLAGS | SCRIPT_VERIFY_PQC), SCRIPT_ERR_MINIMALIF);
}

// TG3, TC1, TC2, TC3, TC4
BOOST_AUTO_TEST_CASE(dispatch)
{
    const PQCKey& pq{Keys()[0]};
    const CKey ec{GenerateRandomKey()};
    const auto tx{SpendTx()};

    // Without an oversized element a 32-byte operand keeps its meaning: an
    // invalid ECDSA public key, for which the check pushes false.
    const CScript legacy{CScript() << pq.hash << OP_CHECKSIG << OP_NOT};
    for (const unsigned int flags : {BASE_FLAGS, PQC_FLAGS}) {
        BOOST_CHECK_EQUAL(VerifyP2WSH(legacy, {{}}, tx, flags), SCRIPT_ERR_OK);
    }

    // An ECDSA check and an ML-DSA-65 check in one script.
    const CScript both{CScript() << ToByteVector(ec.GetPubKey()) << OP_CHECKSIGVERIFY << pq.hash << OP_CHECKSIG};
    BOOST_CHECK_EQUAL(VerifyP2WSH(both, {SignPQC(pq, both, tx), pq.pubkey, SignEC(ec, both, tx)}, tx), SCRIPT_ERR_OK);
    BOOST_CHECK_EQUAL(VerifyP2WSH(both, {SignPQC(pq, both, tx), pq.pubkey, {}}, tx), SCRIPT_ERR_CHECKSIGVERIFY);

    // Fewer than three operands.
    const CScript short_stack{CScript() << OP_DROP << pq.hash << OP_CHECKSIG};
    BOOST_CHECK_EQUAL(VerifyP2WSH(short_stack, {SignPQC(pq, short_stack, tx), pq.pubkey}, tx), SCRIPT_ERR_INVALID_STACK_OPERATION);

    // A failed check fails the script instead of pushing false.
    const CScript negated{CScript() << pq.hash << OP_CHECKSIG << OP_NOT};
    valtype bad{SignPQC(pq, negated, tx)};
    bad[1000] ^= 1;
    BOOST_CHECK_EQUAL(VerifyP2WSH(negated, {bad, pq.pubkey}, tx), SCRIPT_ERR_PQC_SIG);

    // OP_CHECKMULTISIG still performs an ECDSA check, which rejects the signature encoding.
    const CScript multisig{CScript() << OP_1 << OP_SWAP << OP_1 << OP_CHECKMULTISIG};
    const std::vector<valtype> stack{{}, SignPQC(pq, multisig, tx), pq.pubkey};
    BOOST_CHECK_EQUAL(VerifyP2WSH(multisig, stack, tx), SCRIPT_ERR_SIG_DER);
    BOOST_CHECK_EQUAL(VerifyP2WSH(multisig, stack, tx, BASE_FLAGS), SCRIPT_ERR_PUSH_SIZE);
}

// TK1, TK2
BOOST_AUTO_TEST_CASE(public_key_commitment)
{
    const PQCKey& pq{Keys()[0]};
    const PQCKey& other{Keys()[1]};
    const auto tx{SpendTx()};
    const CScript script{SingleScript(pq)};
    const valtype sig{SignPQC(pq, script, tx)};

    // A key that does not hash to the committed value, even with its own valid signature.
    BOOST_CHECK_EQUAL(VerifyP2WSH(script, {SignPQC(other, script, tx), other.pubkey}, tx), SCRIPT_ERR_PQC_PUBKEY);
    // An operand of another size in the place of the key.
    BOOST_CHECK_EQUAL(VerifyP2WSH(script, {sig, pq.pubkey, valtype(33)}, tx), SCRIPT_ERR_PQC_PUBKEY);

    // The hash has to be the literal pushed right before the check.
    const CScript from_witness{CScript() << OP_CHECKSIG};
    BOOST_CHECK_EQUAL(VerifyP2WSH(from_witness, {SignPQC(pq, from_witness, tx), pq.pubkey, pq.hash}, tx), SCRIPT_ERR_PQC_COMMITMENT);

    valtype pushdata_bytes{OP_PUSHDATA1, 32};
    pushdata_bytes.insert(pushdata_bytes.end(), pq.hash.begin(), pq.hash.end());
    pushdata_bytes.push_back(OP_CHECKSIG);
    const CScript pushdata{pushdata_bytes.begin(), pushdata_bytes.end()};
    BOOST_CHECK_EQUAL(VerifyP2WSH(pushdata, {SignPQC(pq, pushdata, tx), pq.pubkey}, tx), SCRIPT_ERR_PQC_COMMITMENT);

    const CScript separated{CScript() << pq.hash << OP_NOP << OP_CHECKSIG};
    BOOST_CHECK_EQUAL(VerifyP2WSH(separated, {SignPQC(pq, separated, tx), pq.pubkey}, tx), SCRIPT_ERR_PQC_COMMITMENT);

    const CScript selected{CScript() << OP_IF << pq.hash << OP_ELSE << other.hash << OP_ENDIF << OP_CHECKSIG};
    BOOST_CHECK_EQUAL(VerifyP2WSH(selected, {SignPQC(pq, selected, tx), pq.pubkey, {1}}, tx), SCRIPT_ERR_PQC_COMMITMENT);

    // Written out per branch, the same choice is valid.
    const CScript branches{CScript() << OP_IF << pq.hash << OP_CHECKSIG << OP_ELSE << other.hash << OP_CHECKSIG << OP_ENDIF};
    BOOST_CHECK_EQUAL(VerifyP2WSH(branches, {SignPQC(pq, branches, tx), pq.pubkey, {1}}, tx), SCRIPT_ERR_OK);
    BOOST_CHECK_EQUAL(VerifyP2WSH(branches, {SignPQC(other, branches, tx), other.pubkey, {}}, tx), SCRIPT_ERR_OK);
}

// TS1, TS2, TS3
BOOST_AUTO_TEST_CASE(signatures)
{
    const PQCKey& pq{Keys()[0]};
    const PQCKey& other{Keys()[1]};
    const auto tx{SpendTx()};
    const CScript script{SingleScript(pq)};
    const valtype sig{SignPQC(pq, script, tx)};

    for (const int hash_type : {0x01, 0x02, 0x03, 0x81, 0x82, 0x83}) {
        BOOST_CHECK_EQUAL(VerifyP2WSH(script, {SignPQC(pq, script, tx, hash_type), pq.pubkey}, tx), SCRIPT_ERR_OK);
    }
    // Any other hash type byte is invalid, even with a signature over the matching digest.
    for (const int hash_type : {0x00, 0x04, 0x40, 0x41, 0x80, 0x84, 0xff}) {
        BOOST_CHECK_EQUAL(VerifyP2WSH(script, {SignPQC(pq, script, tx, hash_type), pq.pubkey}, tx), SCRIPT_ERR_PQC_SIG);
    }
    // The hash type byte is part of the signed digest.
    valtype retyped{sig};
    retyped.back() = SIGHASH_NONE;
    BOOST_CHECK_EQUAL(VerifyP2WSH(script, {retyped, pq.pubkey}, tx), SCRIPT_ERR_PQC_SIG);

    valtype flipped{sig};
    flipped[1000] ^= 1;
    BOOST_CHECK_EQUAL(VerifyP2WSH(script, {flipped, pq.pubkey}, tx), SCRIPT_ERR_PQC_SIG);
    // The digest commits to the amount (BIP143) and to the transaction.
    BOOST_CHECK_EQUAL(VerifyP2WSH(script, {SignPQC(pq, script, tx, SIGHASH_ALL, AMOUNT + 1), pq.pubkey}, tx), SCRIPT_ERR_PQC_SIG);
    auto other_tx{tx};
    other_tx.vout[0].nValue -= 1;
    BOOST_CHECK_EQUAL(VerifyP2WSH(script, {sig, pq.pubkey}, other_tx), SCRIPT_ERR_PQC_SIG);
    // An operand of another size in the place of the signature.
    BOOST_CHECK_EQUAL(VerifyP2WSH(script, {sig, valtype(72), pq.pubkey}, tx), SCRIPT_ERR_PQC_SIG);

    // As for ECDSA, the scriptCode starts after the last executed OP_CODESEPARATOR.
    const CScript separator{CScript() << OP_CODESEPARATOR << pq.hash << OP_CHECKSIG};
    BOOST_CHECK_EQUAL(VerifyP2WSH(separator, {SignPQC(pq, script, tx), pq.pubkey}, tx), SCRIPT_ERR_OK);
    BOOST_CHECK_EQUAL(VerifyP2WSH(separator, {SignPQC(pq, separator, tx), pq.pubkey}, tx), SCRIPT_ERR_PQC_SIG);

    // Signed by another key for this key's script.
    BOOST_CHECK_EQUAL(VerifyP2WSH(script, {SignPQC(other, script, tx), pq.pubkey}, tx), SCRIPT_ERR_PQC_SIG);
}

// TG2
BOOST_AUTO_TEST_CASE(scope)
{
    const PQCKey& pq{Keys()[0]};
    const CKey ec{GenerateRandomKey()};
    const auto tx{SpendTx()};
    const CScript script{SingleScript(pq)};
    const valtype sig{SignPQC(pq, script, tx)};

    // Outside native P2WSH nothing changes: the same error with and without the flag.
    for (const unsigned int flags : {BASE_FLAGS, PQC_FLAGS}) {
        // P2WSH nested in P2SH.
        const CScript redeem{P2WSH(script)};
        BOOST_CHECK_EQUAL(Verify(GetScriptForDestination(ScriptHash(redeem)), CScript() << ToByteVector(redeem),
                                 {sig, pq.pubkey, ToByteVector(script)}, tx, flags),
                          SCRIPT_ERR_PUSH_SIZE);
        // P2WPKH.
        BOOST_CHECK_EQUAL(Verify(CScript() << OP_0 << ToByteVector(Hash160(pq.pubkey)), {}, {sig, pq.pubkey}, tx, flags),
                          SCRIPT_ERR_PUSH_SIZE);
        // P2SH.
        BOOST_CHECK_EQUAL(Verify(GetScriptForDestination(ScriptHash(script)), CScript() << sig << pq.pubkey << ToByteVector(script), {}, tx, flags),
                          SCRIPT_ERR_PUSH_SIZE);
        // Bare script.
        BOOST_CHECK_EQUAL(Verify(script, CScript() << sig << pq.pubkey, {}, tx, flags), SCRIPT_ERR_PUSH_SIZE);
        // Tapscript.
        const CScript leaf{CScript() << OP_CHECKSIG};
        TaprootBuilder builder;
        builder.Add(0, leaf, TAPROOT_LEAF_TAPSCRIPT);
        builder.Finalize(XOnlyPubKey{ec.GetPubKey()});
        const auto control_blocks{builder.GetSpendData().scripts.at({ToByteVector(leaf), TAPROOT_LEAF_TAPSCRIPT})};
        BOOST_CHECK_EQUAL(Verify(GetScriptForDestination(builder.GetOutput()), {},
                                 {sig, pq.pubkey, ToByteVector(leaf), *control_blocks.begin()}, tx, flags),
                          SCRIPT_ERR_PUSH_SIZE);
    }
}

BOOST_AUTO_TEST_CASE(reduced_data_exemption)
{
    // An input exempt from the reduced-data rules keeps the 520-byte limit and
    // can use ML-DSA-65 as well.
    constexpr unsigned int EXEMPT_FLAGS{MANDATORY_SCRIPT_VERIFY_FLAGS | SCRIPT_VERIFY_PQC};
    const PQCKey& pq{Keys()[0]};
    const auto tx{SpendTx()};
    const CScript script{SingleScript(pq)};
    BOOST_CHECK_EQUAL(VerifyP2WSH(script, {SignPQC(pq, script, tx), pq.pubkey}, tx, EXEMPT_FLAGS), SCRIPT_ERR_OK);

    const CScript drop_then_check{CScript() << OP_DROP << pq.hash << OP_CHECKSIG};
    const valtype sig{SignPQC(pq, drop_then_check, tx)};
    // 400 bytes is an ordinary element for an exempt input and too large otherwise.
    BOOST_CHECK_EQUAL(VerifyP2WSH(drop_then_check, {sig, pq.pubkey, valtype(400)}, tx, EXEMPT_FLAGS), SCRIPT_ERR_OK);
    BOOST_CHECK_EQUAL(VerifyP2WSH(drop_then_check, {sig, pq.pubkey, valtype(400)}, tx), SCRIPT_ERR_PUSH_SIZE);
    BOOST_CHECK_EQUAL(VerifyP2WSH(drop_then_check, {sig, pq.pubkey, valtype(521)}, tx, EXEMPT_FLAGS), SCRIPT_ERR_PUSH_SIZE);
}

// TW2: the check count does not depend on the signature cache
BOOST_AUTO_TEST_CASE(signature_cache)
{
    const PQCKey& pq{Keys()[0]};
    const CTransaction tx{SpendTx()};
    const CMutableTransaction mtx{tx};
    SignatureCache cache{DEFAULT_SIGNATURE_CACHE_BYTES};

    const auto verify{[&](const CScript& witness_script, const valtype& sig, bool store) {
        PrecomputedTransactionData txdata;
        txdata.Init(tx, {CTxOut{AMOUNT, P2WSH(witness_script)}});
        CScriptWitness witness;
        witness.stack = {sig, pq.pubkey, ToByteVector(witness_script)};
        ScriptError err;
        VerifyScript({}, P2WSH(witness_script), &witness, PQC_FLAGS, CachingTransactionSignatureChecker(&tx, 0, AMOUNT, store, cache, txdata), &err);
        return err;
    }};
    const auto cached{[&](const CScript& witness_script, const valtype& sig) {
        uint256 entry;
        cache.ComputeEntryPQC(entry, SignatureHash(witness_script, mtx, 0, SIGHASH_ALL, AMOUNT, SigVersion::WITNESS_V0),
                              Span{sig}.first(MLDSA65_SIGNATURE_SIZE), pq.pubkey);
        return cache.Get(entry, /*erase=*/false);
    }};

    const CScript script{SingleScript(pq)};
    const valtype sig{SignPQC(pq, script, mtx)};
    // Not stored unless asked to.
    BOOST_CHECK_EQUAL(verify(script, sig, /*store=*/false), SCRIPT_ERR_OK);
    BOOST_CHECK(!cached(script, sig));
    // A miss and a hit give the same result.
    BOOST_CHECK_EQUAL(verify(script, sig, /*store=*/true), SCRIPT_ERR_OK);
    BOOST_CHECK(cached(script, sig));
    BOOST_CHECK_EQUAL(verify(script, sig, /*store=*/true), SCRIPT_ERR_OK);

    // A failed check is not cached.
    valtype bad{sig};
    bad[1000] ^= 1;
    BOOST_CHECK_EQUAL(verify(script, bad, /*store=*/true), SCRIPT_ERR_PQC_SIG);
    BOOST_CHECK(!cached(script, bad));

    // Two checks of a cached signature are still two checks.
    const CScript twice{CScript() << OP_2DUP << pq.hash << OP_CHECKSIGVERIFY << pq.hash << OP_CHECKSIG};
    const valtype sig_twice{SignPQC(pq, twice, mtx)};
    BOOST_CHECK_EQUAL(verify(twice, sig_twice, /*store=*/true), SCRIPT_ERR_PQC_COUNT);
    BOOST_CHECK(cached(twice, sig_twice));
    BOOST_CHECK_EQUAL(verify(twice, sig_twice, /*store=*/true), SCRIPT_ERR_PQC_COUNT);
}

// TP1
BOOST_AUTO_TEST_CASE(witness_standardness)
{
    const PQCKey& pq{Keys()[0]};
    const CKey ec{GenerateRandomKey()};
    const auto mtx{SpendTx()};
    CCoinsView dummy;
    CCoinsViewCache coins{&dummy};
    std::string reason;
    const auto standard{[&](const CScript& script_pubkey, const CScript& script_sig, const std::vector<valtype>& stack, bool pqc_active) {
        CMutableTransaction tx{mtx};
        tx.vin[0].scriptSig = script_sig;
        tx.vin[0].scriptWitness.stack = stack;
        coins.AddCoin(tx.vin[0].prevout, Coin{CTxOut{AMOUNT, script_pubkey}, 1, false}, /*possible_overwrite=*/true);
        reason.clear();
        return IsWitnessStandard(CTransaction{tx}, coins, "bad-witness-", reason, empty_ignore_rejects, pqc_active);
    }};
    const valtype sig(MLDSA65_SIGNATURE_SIZE + 1);

    const CScript single{SingleScript(pq)};
    const std::vector<valtype> single_stack{sig, pq.pubkey, ToByteVector(single)};
    BOOST_CHECK_EQUAL(GetSerializeSize(single_stack) - PAIR_SIZE, 36U);
    BOOST_CHECK(standard(P2WSH(single), {}, single_stack, /*pqc_active=*/true));
    BOOST_CHECK(!standard(P2WSH(single), {}, single_stack, /*pqc_active=*/false));
    BOOST_CHECK_EQUAL(reason, "bad-witness-witness-size");

    const CScript dual{DualPathScript(ec.GetPubKey(), pq)};
    const std::vector<valtype> dual_stack{sig, pq.pubkey, {}, ToByteVector(dual)};
    BOOST_CHECK_EQUAL(GetSerializeSize(dual_stack) - PAIR_SIZE, 65U);
    BOOST_CHECK(standard(P2WSH(dual), {}, dual_stack, /*pqc_active=*/true));
    // The EC branch is an ordinary witness either way.
    for (const bool pqc_active : {false, true}) {
        BOOST_CHECK(standard(P2WSH(dual), {}, {valtype(72), valtype(33), {1}, ToByteVector(dual)}, pqc_active));
    }

    // Every pair of a multisignature witness is deducted.
    const CScript multisig{MultisigScript(3, 2)};
    std::vector<valtype> multisig_stack{sig, Keys()[2].pubkey, {1}, {}, sig, Keys()[0].pubkey, {1}, ToByteVector(multisig)};
    BOOST_CHECK_EQUAL(GetSerializeSize(multisig_stack) - 2 * PAIR_SIZE, 129U);
    BOOST_CHECK(standard(P2WSH(multisig), {}, multisig_stack, /*pqc_active=*/true));
    const CScript all{MultisigScript(20, 20)};
    std::vector<valtype> all_stack;
    for (size_t i{20}; i > 0; --i) all_stack.insert(all_stack.end(), {sig, Keys()[i - 1].pubkey, {1}});
    all_stack.push_back(ToByteVector(all));
    BOOST_CHECK_EQUAL(GetSerializeSize(all_stack) - 20 * PAIR_SIZE, 830U);
    BOOST_CHECK(standard(P2WSH(all), {}, all_stack, /*pqc_active=*/true));

    // -maxscriptsize limits what is left after deducting the pairs.
    const auto limit{g_script_size_policy_limit};
    g_script_size_policy_limit = 64;
    BOOST_CHECK(!standard(P2WSH(dual), {}, dual_stack, /*pqc_active=*/true));
    BOOST_CHECK_EQUAL(reason, "bad-witness-witness-size");
    BOOST_CHECK(standard(P2WSH(single), {}, single_stack, /*pqc_active=*/true));
    g_script_size_policy_limit = 65;
    BOOST_CHECK(standard(P2WSH(dual), {}, dual_stack, /*pqc_active=*/true));
    g_script_size_policy_limit = limit;

    // Everything next to the pairs keeps the ordinary limits.
    BOOST_CHECK(standard(P2WSH(single), {}, {valtype(80), sig, pq.pubkey, ToByteVector(single)}, /*pqc_active=*/true));
    BOOST_CHECK(!standard(P2WSH(single), {}, {valtype(81), sig, pq.pubkey, ToByteVector(single)}, /*pqc_active=*/true));
    BOOST_CHECK_EQUAL(reason, "bad-witness-stackitem-size");
    std::vector<valtype> bulky(21, valtype(80));
    bulky.insert(bulky.end(), single_stack.begin(), single_stack.end());
    BOOST_CHECK(!standard(P2WSH(single), {}, bulky, /*pqc_active=*/true));
    BOOST_CHECK_EQUAL(reason, "bad-witness-witness-size");

    // Unequal numbers of keys and signatures get no exemption.
    BOOST_CHECK(!standard(P2WSH(single), {}, {sig, pq.pubkey, pq.pubkey, ToByteVector(single)}, /*pqc_active=*/true));
    BOOST_CHECK(!standard(P2WSH(single), {}, {pq.pubkey, ToByteVector(single)}, /*pqc_active=*/true));
    BOOST_CHECK(!standard(P2WSH(single), {}, {sig, ToByteVector(single)}, /*pqc_active=*/true));
    // Nor does anything but native P2WSH.
    const CScript redeem{P2WSH(single)};
    BOOST_CHECK(!standard(GetScriptForDestination(ScriptHash(redeem)), CScript() << ToByteVector(redeem), single_stack, /*pqc_active=*/true));
}

BOOST_AUTO_TEST_SUITE_END()
