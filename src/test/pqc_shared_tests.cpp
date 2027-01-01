// Copyright (c) 2026 The Bitcoin Purity developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

// Shared ML-DSA-65 authorization, doc/purity-pqc-v4-shared-authorization.md.
// The comment on each test names the tests of that document's test plan.

#include <addresstype.h>
#include <coins.h>
#include <consensus/validation.h>
#include <crypto/mldsa65.h>
#include <crypto/sha256.h>
#include <hash.h>
#include <policy/policy.h>
#include <primitives/transaction.h>
#include <script/interpreter.h>
#include <script/script.h>
#include <script/script_error.h>
#include <script/sigcache.h>
#include <serialize.h>
#include <test/util/setup_common.h>

#include <boost/test/unit_test.hpp>

#include <algorithm>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace {

using valtype = std::vector<unsigned char>;

//! Consensus flags with ML-DSA-65 checks, without and with shared authorization.
constexpr unsigned int PQC_FLAGS{MANDATORY_SCRIPT_VERIFY_FLAGS | REDUCED_DATA_MANDATORY_VERIFY_FLAGS | SCRIPT_VERIFY_PQC};
constexpr unsigned int SHARED_FLAGS{PQC_FLAGS | SCRIPT_VERIFY_PQC_SHARED};
constexpr std::string_view TAG{"P2WSH/ML-DSA-65/group/v1"};

struct PQCKey {
    valtype pubkey, seckey, hash;
    explicit PQCKey(unsigned char seed_byte) : hash(CSHA256::OUTPUT_SIZE)
    {
        BOOST_REQUIRE(MLDSA65KeyGen(valtype(MLDSA65_SEED_SIZE, seed_byte), pubkey, seckey));
        CSHA256().Write(pubkey.data(), pubkey.size()).Finalize(hash.data());
    }
    CScript Script() const { return CScript() << hash << OP_CHECKSIG; }
};

const std::vector<PQCKey>& Keys()
{
    static const std::vector<PQCKey> keys{PQCKey{1}, PQCKey{2}, PQCKey{3}};
    return keys;
}

CScript P2WSH(const CScript& witness_script)
{
    return GetScriptForDestination(WitnessV0ScriptHash(witness_script));
}

//! A transaction whose input i spends the single-signature output of key layout[i].
struct Spend {
    std::vector<size_t> layout;
    CMutableTransaction tx;
    std::vector<CTxOut> spent;

    explicit Spend(std::vector<size_t> layout_in) : layout{std::move(layout_in)}
    {
        tx.version = 2;
        tx.vin.resize(layout.size());
        for (size_t i{0}; i < layout.size(); ++i) {
            tx.vin[i].prevout = COutPoint{Txid::FromUint256(uint256{static_cast<uint8_t>(i + 1)}), static_cast<uint32_t>(i)};
            spent.emplace_back(50'000 + i, P2WSH(Keys()[layout[i]].Script()));
        }
        tx.vout = {CTxOut{20'000, CScript() << OP_1}, CTxOut{20'000, CScript() << OP_2}};
    }

    valtype Context(uint32_t index) const
    {
        valtype context{TAG.begin(), TAG.end()};
        const uint256 outputs_hash{(HashWriter{} << spent).GetSHA256()};
        context.insert(context.end(), outputs_hash.begin(), outputs_hash.end());
        for (int shift{0}; shift < 32; shift += 8) context.push_back(index >> shift);
        return context;
    }

    valtype Sign(size_t i, const valtype& context, int hash_type = SIGHASH_ALL) const
    {
        const PQCKey& key{Keys()[layout[i]]};
        const uint256 hash{SignatureHash(key.Script(), tx, i, hash_type, spent[i].nValue, SigVersion::WITNESS_V0)};
        valtype sig;
        BOOST_REQUIRE(MLDSA65Sign(key.seckey, hash, sig, context));
        sig.push_back(static_cast<unsigned char>(hash_type));
        return sig;
    }

    std::vector<valtype>& Stack(size_t i) { return tx.vin[i].scriptWitness.stack; }

    //! The first input of each script carries signature and key, the others the script alone.
    Spend& SignShared()
    {
        std::set<size_t> seen;
        for (size_t i{0}; i < layout.size(); ++i) {
            const PQCKey& key{Keys()[layout[i]]};
            if (seen.insert(layout[i]).second) {
                Stack(i) = {Sign(i, Context(i)), key.pubkey, ToByteVector(key.Script())};
            } else {
                Stack(i) = {ToByteVector(key.Script())};
            }
        }
        return *this;
    }

    Spend& SignIndependent(int hash_type = SIGHASH_ALL)
    {
        for (size_t i{0}; i < layout.size(); ++i) {
            const PQCKey& key{Keys()[layout[i]]};
            Stack(i) = {Sign(i, {}, hash_type), key.pubkey, ToByteVector(key.Script())};
        }
        return *this;
    }

    //! The script error of every input, as block validation would see them.
    std::vector<ScriptError> Verify(unsigned int flags = SHARED_FLAGS) const
    {
        const CTransaction ctx{tx};
        PrecomputedTransactionData txdata;
        txdata.Init(ctx, std::vector<CTxOut>{spent});
        std::vector<ScriptError> errors;
        for (size_t i{0}; i < ctx.vin.size(); ++i) {
            ScriptError err;
            const bool ok{VerifyScript(ctx.vin[i].scriptSig, spent[i].scriptPubKey, &ctx.vin[i].scriptWitness, flags,
                                       TransactionSignatureChecker(&ctx, i, spent[i].nValue, txdata, MissingDataBehavior::ASSERT_FAIL), &err)};
            BOOST_CHECK_EQUAL(ok, err == SCRIPT_ERR_OK);
            errors.push_back(err);
        }
        return errors;
    }

    bool Valid(unsigned int flags = SHARED_FLAGS) const
    {
        const auto errors{Verify(flags)};
        return std::ranges::all_of(errors, [](ScriptError err) { return err == SCRIPT_ERR_OK; });
    }

    //! Every input fails with the given error.
    bool AllFail(ScriptError expected) const
    {
        const auto errors{Verify()};
        return std::ranges::all_of(errors, [&](ScriptError err) { return err == expected; });
    }
};

const std::vector<size_t> LAYOUT{0, 1, 0, 0, 1};

} // namespace

BOOST_FIXTURE_TEST_SUITE(pqc_shared_tests, BasicTestingSetup)

// SA4 to SA8, A01
BOOST_AUTO_TEST_CASE(valid_groups)
{
    for (const std::vector<size_t>& layout : {std::vector<size_t>{0, 0}, LAYOUT, {0, 1, 1}, {1, 0, 0, 2}}) {
        const Spend spend{Spend{layout}.SignShared()};
        BOOST_CHECK(spend.Valid());
        // Without the flag these are ordinary inputs: the script-only ones lack operands and the
        // signatures were not made with the empty context.
        for (size_t i{0}; i < layout.size(); ++i) {
            const bool primary{spend.tx.vin[i].scriptWitness.stack.size() == 3};
            BOOST_CHECK_EQUAL(spend.Verify(PQC_FLAGS)[i], primary ? SCRIPT_ERR_PQC_SIG : SCRIPT_ERR_INVALID_STACK_OPERATION);
        }
    }
    // The weight of the draft's example: 386 + 200N + 5268G.
    BOOST_CHECK_EQUAL(GetTransactionWeight(CTransaction{[] {
        Spend spend{LAYOUT};
        spend.tx.vout = {CTxOut{1, P2WSH(CScript() << OP_1)}, CTxOut{1, P2WSH(CScript() << OP_2)}};
        return spend.SignShared().tx;
    }()}), 11'922);
}

// A02
BOOST_AUTO_TEST_CASE(ordinary_spends_unchanged)
{
    for (const int hash_type : std::vector<int>{SIGHASH_ALL, SIGHASH_NONE, SIGHASH_SINGLE, SIGHASH_ALL | SIGHASH_ANYONECANPAY,
                                                SIGHASH_NONE | SIGHASH_ANYONECANPAY, SIGHASH_SINGLE | SIGHASH_ANYONECANPAY}) {
        Spend spend{{0, 0}};
        BOOST_CHECK(spend.SignIndependent(hash_type).Valid());
    }

    // A witness of one element that is not the single-signature script does not trigger.
    Spend spend{{0, 0}};
    const CScript anyone{CScript() << OP_1};
    spend.spent[1].scriptPubKey = P2WSH(anyone);
    spend.SignIndependent();
    spend.Stack(1) = {ToByteVector(anyone)};
    BOOST_CHECK(spend.Valid());

    // Nested in P2SH the script-only witness is no trigger and fails as before, with and without the flag.
    Spend nested{{0, 0}};
    const CScript script{Keys()[0].Script()};
    nested.SignIndependent();
    nested.spent[1].scriptPubKey = GetScriptForDestination(ScriptHash(P2WSH(script)));
    nested.tx.vin[1].scriptSig = CScript() << ToByteVector(P2WSH(script));
    nested.Stack(1) = {ToByteVector(script)};
    for (const unsigned int flags : {PQC_FLAGS, SHARED_FLAGS}) {
        BOOST_CHECK_EQUAL(nested.Verify(flags)[1], SCRIPT_ERR_INVALID_STACK_OPERATION);
    }
}

// A03
BOOST_AUTO_TEST_CASE(structure)
{
    const auto mutated{[](auto&& mutate) {
        Spend spend{LAYOUT};
        spend.SignShared();
        mutate(spend);
        return spend;
    }};

    // An input that is not the single-signature script beside a script-only input.
    BOOST_CHECK(mutated([](Spend& s) {
        const CScript anyone{CScript() << OP_1};
        s.spent[4].scriptPubKey = P2WSH(anyone);
        s.Stack(4) = {ToByteVector(anyone)};
    }).AllFail(SCRIPT_ERR_PQC_SHARED));
    // No primary input.
    BOOST_CHECK(mutated([](Spend& s) { s.Stack(0) = {s.Stack(0).back()}; }).AllFail(SCRIPT_ERR_PQC_SHARED));
    // The primary input is not the first of its group.
    BOOST_CHECK(mutated([](Spend& s) { std::swap(s.Stack(0), s.Stack(2)); }).AllFail(SCRIPT_ERR_PQC_SHARED));
    // A second primary input.
    BOOST_CHECK(mutated([](Spend& s) { s.Stack(2) = s.Stack(0); }).AllFail(SCRIPT_ERR_PQC_SHARED));
    // An extra element.
    BOOST_CHECK(mutated([](Spend& s) { s.Stack(0).insert(s.Stack(0).begin(), valtype{}); }).AllFail(SCRIPT_ERR_PQC_SHARED));
    BOOST_CHECK(mutated([](Spend& s) { s.Stack(2).insert(s.Stack(2).begin(), valtype{}); }).AllFail(SCRIPT_ERR_PQC_SHARED));
    // Signature or key of another size.
    BOOST_CHECK(mutated([](Spend& s) { s.Stack(0)[0].pop_back(); }).AllFail(SCRIPT_ERR_PQC_SHARED));
    BOOST_CHECK(mutated([](Spend& s) { s.Stack(0)[1].push_back(0); }).AllFail(SCRIPT_ERR_PQC_SHARED));
    // A script that the spent output does not commit to.
    BOOST_CHECK(mutated([](Spend& s) { s.Stack(2) = {ToByteVector(Keys()[2].Script())}; }).AllFail(SCRIPT_ERR_PQC_SHARED));
    // A scriptSig: that input fails as any native witness input with one, the others on the structure.
    const auto script_sig{mutated([](Spend& s) { s.tx.vin[3].scriptSig = CScript() << OP_0; }).Verify()};
    BOOST_CHECK_EQUAL(script_sig[3], SCRIPT_ERR_WITNESS_MALLEATED);
    BOOST_CHECK_EQUAL(script_sig[0], SCRIPT_ERR_PQC_SHARED);
    BOOST_CHECK_EQUAL(script_sig[2], SCRIPT_ERR_PQC_SHARED);

    // The key of another script: only that primary input fails, which makes the transaction invalid.
    const auto wrong_key{mutated([](Spend& s) { s.Stack(0)[1] = Keys()[1].pubkey; }).Verify()};
    BOOST_CHECK_EQUAL(wrong_key[0], SCRIPT_ERR_PQC_PUBKEY);
    BOOST_CHECK_EQUAL(wrong_key[1], SCRIPT_ERR_OK);
    BOOST_CHECK_EQUAL(mutated([](Spend& s) { s.Stack(0)[0] = s.Stack(1)[0]; }).Verify()[0], SCRIPT_ERR_PQC_SIG);
}

// A04, A07
BOOST_AUTO_TEST_CASE(commitments)
{
    const auto primary_error{[](auto&& mutate) {
        Spend spend{LAYOUT};
        spend.SignShared();
        mutate(spend);
        return spend.Verify()[0];
    }};
    BOOST_CHECK_EQUAL(primary_error([](Spend&) {}), SCRIPT_ERR_OK);

    // What SIGHASH_ALL covers.
    BOOST_CHECK_EQUAL(primary_error([](Spend& s) { s.tx.vin[3].prevout.n = 77; }), SCRIPT_ERR_PQC_SIG);
    BOOST_CHECK_EQUAL(primary_error([](Spend& s) { s.tx.vin[4].nSequence = 1; }), SCRIPT_ERR_PQC_SIG);
    BOOST_CHECK_EQUAL(primary_error([](Spend& s) { s.tx.vout[0].nValue = 1; }), SCRIPT_ERR_PQC_SIG);
    BOOST_CHECK_EQUAL(primary_error([](Spend& s) { s.tx.nLockTime = 5; }), SCRIPT_ERR_PQC_SIG);
    // Two inputs of one group exchanged.
    BOOST_CHECK_EQUAL(primary_error([](Spend& s) { std::swap(s.tx.vin[2].prevout, s.tx.vin[3].prevout); }), SCRIPT_ERR_PQC_SIG);
    // What only the hash of the spent outputs covers: the amount of another input, of this or another group.
    BOOST_CHECK_EQUAL(primary_error([](Spend& s) { s.spent[3].nValue = 1; }), SCRIPT_ERR_PQC_SIG);
    BOOST_CHECK_EQUAL(primary_error([](Spend& s) { s.spent[4].nValue = 1; }), SCRIPT_ERR_PQC_SIG);

    // Only SIGHASH_ALL, even with a signature made for the other type.
    for (const int hash_type : std::vector<int>{SIGHASH_NONE, SIGHASH_SINGLE, SIGHASH_ALL | SIGHASH_ANYONECANPAY, 0}) {
        BOOST_CHECK_EQUAL(primary_error([&](Spend& s) { s.Stack(0)[0] = s.Sign(0, s.Context(0), hash_type); }), SCRIPT_ERR_PQC_SIG);
    }

    // The context.
    const auto with_context{[&](auto&& change) {
        return primary_error([&](Spend& s) {
            valtype context{s.Context(0)};
            change(context);
            s.Stack(0)[0] = s.Sign(0, context);
        });
    }};
    BOOST_CHECK_EQUAL(with_context([](valtype&) {}), SCRIPT_ERR_OK);
    BOOST_CHECK_EQUAL(with_context([](valtype& context) { context.clear(); }), SCRIPT_ERR_PQC_SIG);
    BOOST_CHECK_EQUAL(with_context([](valtype& context) { context[0] = 'p'; }), SCRIPT_ERR_PQC_SIG);
    BOOST_CHECK_EQUAL(with_context([](valtype& context) { context[TAG.size()] ^= 1; }), SCRIPT_ERR_PQC_SIG);
    BOOST_CHECK_EQUAL(with_context([](valtype& context) { context[TAG.size() + 32] = 2; }), SCRIPT_ERR_PQC_SIG);
    BOOST_CHECK_EQUAL(with_context([](valtype& context) { context.push_back(0); }), SCRIPT_ERR_PQC_SIG);

    // A group of one inside a shared transaction uses the group context too.
    Spend single{{0, 1, 1}};
    single.SignShared();
    single.Stack(0)[0] = single.Sign(0, {});
    BOOST_CHECK_EQUAL(single.Verify()[0], SCRIPT_ERR_PQC_SIG);

    // An ordinary transaction with one witness replaced by the script is no shared transaction.
    Spend stripped{{0, 0}};
    stripped.SignIndependent();
    stripped.Stack(1) = {stripped.Stack(1).back()};
    BOOST_CHECK_EQUAL(stripped.Verify()[0], SCRIPT_ERR_PQC_SIG);
    // Group signatures copied onto every input make no ordinary transaction.
    Spend copied{{0, 0}};
    copied.SignShared();
    copied.Stack(1) = copied.Stack(0);
    BOOST_CHECK(copied.AllFail(SCRIPT_ERR_PQC_SIG));
}

// SA4: without the spent outputs of the whole transaction no input passes as shared
BOOST_AUTO_TEST_CASE(missing_transaction_context)
{
    const Spend spend{Spend{{0, 0}}.SignShared()};
    const CTransaction tx{spend.tx};
    PrecomputedTransactionData no_spent_outputs{tx};
    for (size_t i{0}; i < 2; ++i) {
        const ScriptError expected{i == 0 ? SCRIPT_ERR_PQC_SIG : SCRIPT_ERR_INVALID_STACK_OPERATION};
        ScriptError err;
        BOOST_CHECK(!VerifyScript({}, spend.spent[i].scriptPubKey, &tx.vin[i].scriptWitness, SHARED_FLAGS,
                                  TransactionSignatureChecker(&tx, i, spend.spent[i].nValue, MissingDataBehavior::FAIL), &err));
        BOOST_CHECK_EQUAL(err, expected);
        BOOST_CHECK(!VerifyScript({}, spend.spent[i].scriptPubKey, &tx.vin[i].scriptWitness, SHARED_FLAGS,
                                  TransactionSignatureChecker(&tx, i, spend.spent[i].nValue, no_spent_outputs, MissingDataBehavior::FAIL), &err));
        BOOST_CHECK_EQUAL(err, expected);
    }
}

// A05: the signature cache keeps the two kinds of signature apart
BOOST_AUTO_TEST_CASE(signature_cache)
{
    const Spend spend{Spend{{0, 0}}.SignShared()};
    const CTransaction tx{spend.tx};
    SignatureCache cache{DEFAULT_SIGNATURE_CACHE_BYTES};
    const auto verify{[&](bool store) {
        PrecomputedTransactionData txdata;
        txdata.Init(tx, std::vector<CTxOut>{spend.spent});
        ScriptError err;
        VerifyScript({}, spend.spent[0].scriptPubKey, &tx.vin[0].scriptWitness, SHARED_FLAGS,
                     CachingTransactionSignatureChecker(&tx, 0, spend.spent[0].nValue, store, cache, txdata), &err);
        return err;
    }};
    const auto cached{[&](const valtype& context) {
        const valtype& sig{tx.vin[0].scriptWitness.stack[0]};
        uint256 entry;
        cache.ComputeEntryPQC(entry, SignatureHash(Keys()[0].Script(), spend.tx, 0, SIGHASH_ALL, spend.spent[0].nValue, SigVersion::WITNESS_V0),
                              Span{sig}.first(MLDSA65_SIGNATURE_SIZE), Keys()[0].pubkey, context);
        return cache.Get(entry, /*erase=*/false);
    }};

    BOOST_CHECK_EQUAL(verify(/*store=*/false), SCRIPT_ERR_OK);
    BOOST_CHECK(!cached(spend.Context(0)));
    BOOST_CHECK_EQUAL(verify(/*store=*/true), SCRIPT_ERR_OK);
    BOOST_CHECK(cached(spend.Context(0)));
    BOOST_CHECK_EQUAL(verify(/*store=*/true), SCRIPT_ERR_OK);
    // Not stored as a signature with the empty context, which an ordinary check would look up.
    BOOST_CHECK(!cached({}));
    BOOST_CHECK(!cached(spend.Context(1)));
}

// Relay policy
BOOST_AUTO_TEST_CASE(witness_standardness)
{
    const Spend spend{Spend{LAYOUT}.SignShared()};
    CCoinsView dummy;
    CCoinsViewCache coins{&dummy};
    for (size_t i{0}; i < spend.tx.vin.size(); ++i) {
        coins.AddCoin(spend.tx.vin[i].prevout, Coin{spend.spent[i], 1, false}, /*possible_overwrite=*/false);
    }
    std::string reason;
    BOOST_CHECK(IsWitnessStandard(CTransaction{spend.tx}, coins, "bad-witness-", reason, {}, /*pqc_active=*/true));
    BOOST_CHECK(!IsWitnessStandard(CTransaction{spend.tx}, coins, "bad-witness-", reason, {}, /*pqc_active=*/false));
}

BOOST_AUTO_TEST_SUITE_END()
