// Copyright (c) 2026 The Bitcoin Purity developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

// Script rules for ML-DSA-65 signature checks, doc/purity-pqc-consensus.md.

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

#include <string>
#include <vector>

namespace {

using valtype = std::vector<unsigned char>;

constexpr CAmount AMOUNT{50'000};
//! Consensus flags after Purity activation, without and with ML-DSA-65 checks.
constexpr unsigned int BASE_FLAGS{MANDATORY_SCRIPT_VERIFY_FLAGS | REDUCED_DATA_MANDATORY_VERIFY_FLAGS};
constexpr unsigned int PQC_FLAGS{BASE_FLAGS | SCRIPT_VERIFY_PQC};

struct PQCKey {
    valtype pubkey, seckey;
    explicit PQCKey(unsigned char seed_byte)
    {
        BOOST_REQUIRE(MLDSA65KeyGen(valtype(MLDSA65_SEED_SIZE, seed_byte), pubkey, seckey));
    }
};

valtype Sha256(const valtype& data)
{
    valtype hash(CSHA256::OUTPUT_SIZE);
    CSHA256().Write(data.data(), data.size()).Finalize(hash.data());
    return hash;
}

//! OP_DUP OP_SHA256 <hash> OP_EQUALVERIFY OP_CHECKSIG
CScript PQCScript(const PQCKey& key)
{
    return CScript() << OP_DUP << OP_SHA256 << Sha256(key.pubkey) << OP_EQUALVERIFY << OP_CHECKSIG;
}

CScript DualPathScript(const CPubKey& ec, const PQCKey& pq)
{
    return CScript() << OP_IF
                     << OP_DUP << OP_HASH160 << ToByteVector(ec.GetID()) << OP_EQUALVERIFY << OP_CHECKSIG
                     << OP_ELSE
                     << OP_DUP << OP_SHA256 << Sha256(pq.pubkey) << OP_EQUALVERIFY << OP_CHECKSIG
                     << OP_ENDIF;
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
ScriptError VerifyP2WSH(const CScript& witness_script, std::vector<valtype> stack, const CMutableTransaction& tx, unsigned int flags)
{
    stack.push_back(ToByteVector(witness_script));
    return Verify(P2WSH(witness_script), {}, stack, tx, flags);
}

} // namespace

BOOST_FIXTURE_TEST_SUITE(pqc_script_tests, BasicTestingSetup)

BOOST_AUTO_TEST_CASE(standard_scripts)
{
    const PQCKey pq{1};
    const CKey ec{GenerateRandomKey()};
    const auto tx{SpendTx()};

    const CScript pure{PQCScript(pq)};
    BOOST_CHECK_EQUAL(pure.size(), 37U);
    const std::vector<valtype> pure_stack{SignPQC(pq, pure, tx), pq.pubkey};
    BOOST_CHECK_EQUAL(VerifyP2WSH(pure, pure_stack, tx, PQC_FLAGS), SCRIPT_ERR_OK);
    BOOST_CHECK_EQUAL(VerifyP2WSH(pure, pure_stack, tx, STANDARD_SCRIPT_VERIFY_FLAGS | SCRIPT_VERIFY_PQC), SCRIPT_ERR_OK);
    // Without the flag the elements are simply too large.
    BOOST_CHECK_EQUAL(VerifyP2WSH(pure, pure_stack, tx, BASE_FLAGS), SCRIPT_ERR_PUSH_SIZE);
    BOOST_CHECK_EQUAL(VerifyP2WSH(pure, pure_stack, tx, STANDARD_SCRIPT_VERIFY_FLAGS), SCRIPT_ERR_PUSH_SIZE);

    const CScript dual{DualPathScript(ec.GetPubKey(), pq)};
    BOOST_CHECK_EQUAL(dual.size(), 65U);
    const std::vector<valtype> pq_branch{SignPQC(pq, dual, tx), pq.pubkey, {}};
    BOOST_CHECK_EQUAL(VerifyP2WSH(dual, pq_branch, tx, PQC_FLAGS), SCRIPT_ERR_OK);
    BOOST_CHECK_EQUAL(VerifyP2WSH(dual, pq_branch, tx, STANDARD_SCRIPT_VERIFY_FLAGS | SCRIPT_VERIFY_PQC), SCRIPT_ERR_OK);
    BOOST_CHECK_EQUAL(VerifyP2WSH(dual, pq_branch, tx, BASE_FLAGS), SCRIPT_ERR_PUSH_SIZE);

    // The EC branch does not depend on the flag.
    const std::vector<valtype> ec_branch{SignEC(ec, dual, tx), ToByteVector(ec.GetPubKey()), {1}};
    for (const unsigned int flags : {BASE_FLAGS, PQC_FLAGS, STANDARD_SCRIPT_VERIFY_FLAGS, STANDARD_SCRIPT_VERIFY_FLAGS | SCRIPT_VERIFY_PQC}) {
        BOOST_CHECK_EQUAL(VerifyP2WSH(dual, ec_branch, tx, flags), SCRIPT_ERR_OK);
    }
}

BOOST_AUTO_TEST_CASE(hash_types)
{
    const PQCKey pq{2};
    const auto tx{SpendTx()};
    const CScript script{PQCScript(pq)};

    for (const int hash_type : {0x01, 0x02, 0x03, 0x81, 0x82, 0x83}) {
        BOOST_CHECK_EQUAL(VerifyP2WSH(script, {SignPQC(pq, script, tx, hash_type), pq.pubkey}, tx, PQC_FLAGS), SCRIPT_ERR_OK);
    }
    // Any other hash type byte is invalid, even with a signature over the matching digest.
    for (const int hash_type : {0x00, 0x04, 0x40, 0x41, 0x80, 0x84, 0xff}) {
        BOOST_CHECK_EQUAL(VerifyP2WSH(script, {SignPQC(pq, script, tx, hash_type), pq.pubkey}, tx, PQC_FLAGS), SCRIPT_ERR_PQC_SIG);
    }
    // The hash type byte is part of the signed digest.
    valtype sig{SignPQC(pq, script, tx, SIGHASH_ALL)};
    sig.back() = SIGHASH_NONE;
    BOOST_CHECK_EQUAL(VerifyP2WSH(script, {sig, pq.pubkey}, tx, PQC_FLAGS), SCRIPT_ERR_PQC_SIG);
}

BOOST_AUTO_TEST_CASE(invalid_signatures)
{
    const PQCKey pq{3}, other{4};
    const auto tx{SpendTx()};
    const CScript script{PQCScript(pq)};
    const valtype sig{SignPQC(pq, script, tx)};

    valtype flipped{sig};
    flipped[1000] ^= 1;
    BOOST_CHECK_EQUAL(VerifyP2WSH(script, {flipped, pq.pubkey}, tx, PQC_FLAGS), SCRIPT_ERR_PQC_SIG);
    // Signed by another key.
    BOOST_CHECK_EQUAL(VerifyP2WSH(script, {SignPQC(other, script, tx), pq.pubkey}, tx, PQC_FLAGS), SCRIPT_ERR_PQC_SIG);
    // The digest commits to the amount (BIP143).
    BOOST_CHECK_EQUAL(VerifyP2WSH(script, {SignPQC(pq, script, tx, SIGHASH_ALL, AMOUNT + 1), pq.pubkey}, tx, PQC_FLAGS), SCRIPT_ERR_PQC_SIG);
    // A different transaction.
    auto other_tx{tx};
    other_tx.vout[0].nValue -= 1;
    BOOST_CHECK_EQUAL(VerifyP2WSH(script, {sig, pq.pubkey}, other_tx, PQC_FLAGS), SCRIPT_ERR_PQC_SIG);
    // The script decides how the key is bound; here a key that does not match the hash.
    BOOST_CHECK_EQUAL(VerifyP2WSH(script, {SignPQC(other, script, tx), other.pubkey}, tx, PQC_FLAGS), SCRIPT_ERR_EQUALVERIFY);

    // A failed check fails the script instead of pushing false: replace the
    // signature operand by an empty one and negate the result.
    const CScript negated{CScript() << OP_SWAP << OP_DROP << OP_0 << OP_SWAP << OP_CHECKSIG << OP_NOT};
    BOOST_CHECK_EQUAL(VerifyP2WSH(negated, {SignPQC(pq, negated, tx), pq.pubkey}, tx, PQC_FLAGS), SCRIPT_ERR_PQC_SIG);
}

BOOST_AUTO_TEST_CASE(oversized_elements)
{
    const PQCKey pq{5};
    const auto tx{SpendTx()};
    const CScript script{PQCScript(pq)};
    const valtype sig{SignPQC(pq, script, tx)};
    const CScript drop_one{CScript() << OP_DROP << OP_1};

    // A public key or a signature alone.
    BOOST_CHECK_EQUAL(VerifyP2WSH(drop_one, {pq.pubkey}, tx, PQC_FLAGS), SCRIPT_ERR_PQC_OBJECTS);
    BOOST_CHECK_EQUAL(VerifyP2WSH(drop_one, {sig}, tx, PQC_FLAGS), SCRIPT_ERR_PQC_OBJECTS);
    // More than one of either.
    const CScript drop_then_check{CScript() << OP_DROP << OP_DUP << OP_SHA256 << Sha256(pq.pubkey) << OP_EQUALVERIFY << OP_CHECKSIG};
    BOOST_CHECK_EQUAL(VerifyP2WSH(drop_then_check, {SignPQC(pq, drop_then_check, tx), pq.pubkey, pq.pubkey}, tx, PQC_FLAGS), SCRIPT_ERR_PQC_OBJECTS);
    BOOST_CHECK_EQUAL(VerifyP2WSH(drop_then_check, {SignPQC(pq, drop_then_check, tx), pq.pubkey, sig}, tx, PQC_FLAGS), SCRIPT_ERR_PQC_OBJECTS);
    // The pair plus an oversized element of another length.
    BOOST_CHECK_EQUAL(VerifyP2WSH(drop_then_check, {SignPQC(pq, drop_then_check, tx), pq.pubkey, valtype(600)}, tx, PQC_FLAGS), SCRIPT_ERR_PUSH_SIZE);
    // Neighbouring lengths get no exemption.
    for (const size_t size : {MLDSA65_PUBKEY_SIZE - 1, MLDSA65_PUBKEY_SIZE + 1, MLDSA65_SIGNATURE_SIZE, MLDSA65_SIGNATURE_SIZE + 2}) {
        BOOST_CHECK_EQUAL(VerifyP2WSH(drop_one, {valtype(size)}, tx, PQC_FLAGS), SCRIPT_ERR_PUSH_SIZE);
    }
    // A push inside the witnessScript is not exempt.
    const CScript embedded{CScript() << pq.pubkey << OP_DROP << OP_1};
    BOOST_CHECK_EQUAL(VerifyP2WSH(embedded, {}, tx, PQC_FLAGS), SCRIPT_ERR_PUSH_SIZE);

    // Two junk elements of the exempt lengths next to a real pair that is
    // checked twice: the element count balances twice the number of checks, but
    // the junk is rejected.
    const CScript twice{CScript() << OP_2DROP << OP_2DUP << OP_CHECKSIGVERIFY << OP_CHECKSIG};
    BOOST_CHECK_EQUAL(VerifyP2WSH(twice, {SignPQC(pq, twice, tx), pq.pubkey, valtype(MLDSA65_PUBKEY_SIZE), valtype(MLDSA65_SIGNATURE_SIZE + 1)}, tx, PQC_FLAGS), SCRIPT_ERR_PQC_OBJECTS);
}

BOOST_AUTO_TEST_CASE(check_count)
{
    const PQCKey pq{6}, pq2{7};
    const CKey ec{GenerateRandomKey()};
    const auto tx{SpendTx()};

    // The smallest script that can use the pair.
    const CScript once{CScript() << OP_CHECKSIG};
    BOOST_CHECK_EQUAL(VerifyP2WSH(once, {SignPQC(pq, once, tx), pq.pubkey}, tx, PQC_FLAGS), SCRIPT_ERR_OK);
    // The pair is present but never checked.
    const CScript unused{CScript() << OP_2DROP << OP_1};
    BOOST_CHECK_EQUAL(VerifyP2WSH(unused, {SignPQC(pq, unused, tx), pq.pubkey}, tx, PQC_FLAGS), SCRIPT_ERR_PQC_COUNT);
    // The same pair checked twice.
    const CScript twice{CScript() << OP_2DUP << OP_CHECKSIGVERIFY << OP_CHECKSIG};
    BOOST_CHECK_EQUAL(VerifyP2WSH(twice, {SignPQC(pq, twice, tx), pq.pubkey}, tx, PQC_FLAGS), SCRIPT_ERR_PQC_COUNT);

    // One ML-DSA-65 check combined with an ECDSA check.
    const CScript both{CScript() << ToByteVector(ec.GetPubKey()) << OP_CHECKSIGVERIFY
                                 << OP_DUP << OP_SHA256 << Sha256(pq.pubkey) << OP_EQUALVERIFY << OP_CHECKSIG};
    BOOST_CHECK_EQUAL(VerifyP2WSH(both, {SignPQC(pq, both, tx), pq.pubkey, SignEC(ec, both, tx)}, tx, PQC_FLAGS), SCRIPT_ERR_OK);
    // Without the ECDSA signature the script still fails.
    BOOST_CHECK_EQUAL(VerifyP2WSH(both, {SignPQC(pq, both, tx), pq.pubkey, {}}, tx, PQC_FLAGS), SCRIPT_ERR_CHECKSIGVERIFY);

    // Different keys in different branches.
    const CScript branches{CScript() << OP_IF
                                     << OP_DUP << OP_SHA256 << Sha256(pq.pubkey) << OP_EQUALVERIFY << OP_CHECKSIG
                                     << OP_ELSE
                                     << OP_DUP << OP_SHA256 << Sha256(pq2.pubkey) << OP_EQUALVERIFY << OP_CHECKSIG
                                     << OP_ENDIF};
    BOOST_CHECK_EQUAL(VerifyP2WSH(branches, {SignPQC(pq, branches, tx), pq.pubkey, {1}}, tx, PQC_FLAGS), SCRIPT_ERR_OK);
    BOOST_CHECK_EQUAL(VerifyP2WSH(branches, {SignPQC(pq2, branches, tx), pq2.pubkey, {}}, tx, PQC_FLAGS), SCRIPT_ERR_OK);
}

BOOST_AUTO_TEST_CASE(checkmultisig_unchanged)
{
    const PQCKey pq{8};
    const auto tx{SpendTx()};
    // 1-of-1 OP_CHECKMULTISIG taking the key from the witness stack.
    const CScript script{CScript() << OP_1 << OP_SWAP << OP_1 << OP_CHECKMULTISIG};
    const std::vector<valtype> stack{{}, SignPQC(pq, script, tx), pq.pubkey};
    // It still performs an ECDSA check, which rejects the signature encoding.
    BOOST_CHECK_EQUAL(VerifyP2WSH(script, stack, tx, PQC_FLAGS), SCRIPT_ERR_SIG_DER);
    BOOST_CHECK_EQUAL(VerifyP2WSH(script, stack, tx, BASE_FLAGS), SCRIPT_ERR_PUSH_SIZE);
}

BOOST_AUTO_TEST_CASE(scope)
{
    const PQCKey pq{9};
    const CKey ec{GenerateRandomKey()};
    const auto tx{SpendTx()};
    const CScript script{PQCScript(pq)};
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
    const PQCKey pq{10};
    const auto tx{SpendTx()};
    const CScript script{PQCScript(pq)};
    BOOST_CHECK_EQUAL(VerifyP2WSH(script, {SignPQC(pq, script, tx), pq.pubkey}, tx, EXEMPT_FLAGS), SCRIPT_ERR_OK);

    const CScript drop_then_check{CScript() << OP_DROP << OP_DUP << OP_SHA256 << Sha256(pq.pubkey) << OP_EQUALVERIFY << OP_CHECKSIG};
    const valtype sig{SignPQC(pq, drop_then_check, tx)};
    // 400 bytes is an ordinary element for an exempt input and too large otherwise.
    BOOST_CHECK_EQUAL(VerifyP2WSH(drop_then_check, {sig, pq.pubkey, valtype(400)}, tx, EXEMPT_FLAGS), SCRIPT_ERR_OK);
    BOOST_CHECK_EQUAL(VerifyP2WSH(drop_then_check, {sig, pq.pubkey, valtype(400)}, tx, PQC_FLAGS), SCRIPT_ERR_PUSH_SIZE);
    BOOST_CHECK_EQUAL(VerifyP2WSH(drop_then_check, {sig, pq.pubkey, valtype(521)}, tx, EXEMPT_FLAGS), SCRIPT_ERR_PUSH_SIZE);
}

BOOST_AUTO_TEST_CASE(codeseparator)
{
    const PQCKey pq{11};
    const auto tx{SpendTx()};
    const CScript script{CScript() << OP_DUP << OP_SHA256 << Sha256(pq.pubkey) << OP_EQUALVERIFY << OP_CODESEPARATOR << OP_CHECKSIG};
    // As for ECDSA, the scriptCode starts after the last executed OP_CODESEPARATOR.
    const CScript script_code{CScript() << OP_CHECKSIG};
    BOOST_CHECK_EQUAL(VerifyP2WSH(script, {SignPQC(pq, script_code, tx), pq.pubkey}, tx, PQC_FLAGS), SCRIPT_ERR_OK);
    BOOST_CHECK_EQUAL(VerifyP2WSH(script, {SignPQC(pq, script, tx), pq.pubkey}, tx, PQC_FLAGS), SCRIPT_ERR_PQC_SIG);
}

BOOST_AUTO_TEST_CASE(signature_cache)
{
    const PQCKey pq{12};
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

    const CScript script{PQCScript(pq)};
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

    // The check count does not depend on the cache: two checks of a cached
    // signature are still two checks.
    const CScript twice{CScript() << OP_2DUP << OP_CHECKSIGVERIFY << OP_CHECKSIG};
    const valtype sig_twice{SignPQC(pq, twice, mtx)};
    const CScript once{CScript() << OP_2DUP << OP_CHECKSIGVERIFY << OP_2DROP << OP_1};
    BOOST_CHECK_EQUAL(verify(twice, sig_twice, /*store=*/true), SCRIPT_ERR_PQC_COUNT);
    BOOST_CHECK(cached(twice, sig_twice));
    BOOST_CHECK_EQUAL(verify(twice, sig_twice, /*store=*/true), SCRIPT_ERR_PQC_COUNT);
    BOOST_CHECK_EQUAL(verify(once, SignPQC(pq, once, mtx), /*store=*/true), SCRIPT_ERR_OK);
}

BOOST_AUTO_TEST_CASE(witness_standardness)
{
    const PQCKey pq{13};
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
    constexpr size_t PAIR_SIZE{5268};

    const CScript pure{PQCScript(pq)};
    const std::vector<valtype> pure_stack{sig, pq.pubkey, ToByteVector(pure)};
    BOOST_CHECK_EQUAL(GetSerializeSize(pure_stack) - PAIR_SIZE, 39U);
    BOOST_CHECK(standard(P2WSH(pure), {}, pure_stack, /*pqc_active=*/true));
    BOOST_CHECK(!standard(P2WSH(pure), {}, pure_stack, /*pqc_active=*/false));
    BOOST_CHECK_EQUAL(reason, "bad-witness-witness-size");

    const CScript dual{DualPathScript(ec.GetPubKey(), pq)};
    const std::vector<valtype> dual_stack{sig, pq.pubkey, {}, ToByteVector(dual)};
    BOOST_CHECK_EQUAL(GetSerializeSize(dual_stack) - PAIR_SIZE, 68U);
    BOOST_CHECK(standard(P2WSH(dual), {}, dual_stack, /*pqc_active=*/true));
    // The EC branch is an ordinary witness either way.
    for (const bool pqc_active : {false, true}) {
        BOOST_CHECK(standard(P2WSH(dual), {}, {valtype(72), valtype(33), {1}, ToByteVector(dual)}, pqc_active));
    }

    // -maxscriptsize limits what is left after deducting the pair.
    const auto limit{g_script_size_policy_limit};
    g_script_size_policy_limit = 67;
    BOOST_CHECK(!standard(P2WSH(dual), {}, dual_stack, /*pqc_active=*/true));
    BOOST_CHECK_EQUAL(reason, "bad-witness-witness-size");
    BOOST_CHECK(standard(P2WSH(pure), {}, pure_stack, /*pqc_active=*/true));
    g_script_size_policy_limit = 68;
    BOOST_CHECK(standard(P2WSH(dual), {}, dual_stack, /*pqc_active=*/true));
    g_script_size_policy_limit = limit;

    // Everything next to the pair keeps the ordinary limits.
    BOOST_CHECK(standard(P2WSH(pure), {}, {valtype(80), sig, pq.pubkey, ToByteVector(pure)}, /*pqc_active=*/true));
    BOOST_CHECK(!standard(P2WSH(pure), {}, {valtype(81), sig, pq.pubkey, ToByteVector(pure)}, /*pqc_active=*/true));
    BOOST_CHECK_EQUAL(reason, "bad-witness-stackitem-size");
    std::vector<valtype> bulky(21, valtype(80));
    bulky.insert(bulky.end(), pure_stack.begin(), pure_stack.end());
    BOOST_CHECK(!standard(P2WSH(pure), {}, bulky, /*pqc_active=*/true));
    BOOST_CHECK_EQUAL(reason, "bad-witness-witness-size");

    // Only exactly one key and one signature are exempt.
    BOOST_CHECK(!standard(P2WSH(pure), {}, {sig, pq.pubkey, pq.pubkey, ToByteVector(pure)}, /*pqc_active=*/true));
    BOOST_CHECK(!standard(P2WSH(pure), {}, {pq.pubkey, ToByteVector(pure)}, /*pqc_active=*/true));
    BOOST_CHECK(!standard(P2WSH(pure), {}, {sig, ToByteVector(pure)}, /*pqc_active=*/true));
    // And only for native P2WSH.
    const CScript redeem{P2WSH(pure)};
    BOOST_CHECK(!standard(GetScriptForDestination(ScriptHash(redeem)), CScript() << ToByteVector(redeem), pure_stack, /*pqc_active=*/true));
}

BOOST_AUTO_TEST_SUITE_END()
