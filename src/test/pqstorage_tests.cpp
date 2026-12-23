// Copyright (c) 2026 The Bitcoin Purity developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

// Record formats and field identification of the post-quantum witness storage
// mode, doc/purity-pqc-witness-storage.md. The comment on each test names the
// rules or the entries of that document's test plan.

#include <crypto/common.h>
#include <crypto/mldsa65.h>
#include <crypto/sha256.h>
#include <node/pqstorage.h>
#include <primitives/block.h>
#include <primitives/transaction.h>
#include <script/interpreter.h>
#include <script/script.h>
#include <streams.h>
#include <test/util/setup_common.h>

#include <boost/test/unit_test.hpp>

#include <set>
#include <string>
#include <vector>

using node::PQField;
using node::PQ_KIND_PUBKEY;
using node::PQ_KIND_SIGNATURE;

namespace {

using valtype = std::vector<unsigned char>;
using Fields = std::vector<std::pair<uint32_t, uint8_t>>;

//! Elements of the right sizes; the formats do not look at their content.
valtype Sig(unsigned char fill) { valtype sig(MLDSA65_SIGNATURE_SIZE + 1, fill); sig.back() = SIGHASH_ALL; return sig; }
valtype Key(unsigned char fill) { return valtype(MLDSA65_PUBKEY_SIZE, fill); }
valtype Hash32(unsigned char fill) { return valtype(32, fill); }

valtype Single(unsigned char key) { return ToByteVector(CScript() << Hash32(key) << OP_CHECKSIG); }

valtype DualPath(unsigned char key)
{
    return ToByteVector(CScript() << OP_IF << OP_DUP << OP_HASH160 << valtype(20, 7) << OP_EQUALVERIFY << OP_CHECKSIG
                                  << OP_ELSE << Hash32(key) << OP_CHECKSIG << OP_ENDIF);
}

valtype Multisig(size_t n, int64_t m, bool repeat = false)
{
    CScript script;
    script << OP_0 << OP_TOALTSTACK;
    for (size_t i{0}; i < n; ++i) {
        script << OP_IF << Hash32(repeat ? 1 : i + 1) << OP_CHECKSIGVERIFY << OP_FROMALTSTACK << OP_1ADD << OP_TOALTSTACK << OP_ENDIF;
    }
    return ToByteVector(script << OP_FROMALTSTACK << m << OP_NUMEQUAL);
}

//! Witness of the multisignature script: from the last key to the first, a signer gives signature, key and 01.
std::vector<valtype> MultisigStack(size_t n, const std::set<size_t>& signers, const valtype& script)
{
    std::vector<valtype> stack;
    for (size_t left{n}; left > 0; --left) {
        const size_t i{left - 1};
        if (signers.contains(i)) {
            stack.push_back(Sig(i));
            stack.push_back(Key(i));
            stack.push_back({1});
        } else {
            stack.emplace_back();
        }
    }
    stack.push_back(script);
    return stack;
}

CTransactionRef Tx(const std::vector<std::vector<valtype>>& witnesses)
{
    CMutableTransaction tx;
    tx.vin.resize(witnesses.size());
    for (size_t i{0}; i < witnesses.size(); ++i) {
        tx.vin[i].prevout = COutPoint{Txid::FromUint256(uint256{static_cast<uint8_t>(i + 1)}), 0};
        tx.vin[i].scriptWitness.stack = witnesses[i];
    }
    tx.vout = {CTxOut{1000, CScript() << OP_TRUE}};
    return MakeTransactionRef(tx);
}

//! A coinbase, a transaction with a single-signature, a secondary and an ordinary input, and a 2-of-3 spend.
CBlock TestBlock()
{
    CBlock block;
    block.nVersion = 4;
    block.nTime = 1;
    block.nBits = 0x207fffff;
    CMutableTransaction coinbase;
    coinbase.vin.resize(1);
    coinbase.vin[0].scriptSig = CScript() << 1 << OP_0;
    coinbase.vin[0].scriptWitness.stack = {valtype(32)};
    coinbase.vout = {CTxOut{50, CScript() << OP_TRUE}};
    block.vtx = {MakeTransactionRef(coinbase),
                 Tx({{Sig(0xa1), Key(0xa2), Single(1)}, {Single(1)}, {valtype{1, 2, 3}, ToByteVector(CScript() << OP_DROP << OP_TRUE)}}),
                 Tx({MultisigStack(3, {0, 2}, Multisig(3, 2))})};
    return block;
}

std::vector<uint8_t> Serialize(const CBlock& block)
{
    std::vector<uint8_t> raw;
    VectorWriter{raw, 0} << TX_WITH_WITNESS(block);
    return raw;
}

//! The fields the candidate scan finds in a block.
std::vector<PQField> Scan(const CBlock& block)
{
    std::vector<PQField> fields;
    for (uint32_t t{1}; t < block.vtx.size(); ++t) {
        for (uint32_t i{0}; i < block.vtx[t]->vin.size(); ++i) {
            for (const auto& [stack, kind] : node::PQCandidateFields(block.vtx[t]->vin[i].scriptWitness.stack)) fields.push_back({t, i, stack, kind});
        }
    }
    return fields;
}

//! Recompute the trailing checksum of a record after changing it.
std::vector<uint8_t> Resealed(std::vector<uint8_t> record)
{
    CSHA256().Write(record.data(), record.size() - 32).Finalize(&record[record.size() - 32]);
    return record;
}

bool Joins(const std::vector<uint8_t>& kept, const std::vector<uint8_t>& body)
{
    std::string error;
    const bool ok{node::PQJoinBlock(kept, body, error).has_value()};
    BOOST_CHECK_EQUAL(ok, error.empty());
    return ok;
}

} // namespace

BOOST_FIXTURE_TEST_SUITE(pqstorage_tests, BasicTestingSetup)

// ST3 candidate scan, B01
BOOST_AUTO_TEST_CASE(candidate_scan)
{
    const Fields pair{{0, PQ_KIND_SIGNATURE}, {1, PQ_KIND_PUBKEY}};

    // The single-signature script, exactly three elements.
    BOOST_CHECK(node::PQCandidateFields({Sig(1), Key(1), Single(1)}) == pair);
    BOOST_CHECK(node::PQCandidateFields({Single(1)}).empty());
    BOOST_CHECK(node::PQCandidateFields({valtype{}, Sig(1), Key(1), Single(1)}).empty());
    // A pair in the right place with one element more is not a spend of this script.
    BOOST_CHECK(node::PQCandidateFields({Sig(1), Key(1), valtype{}, Single(1)}).empty());
    BOOST_CHECK(node::PQCandidateFields({Sig(1), Key(1), valtype{1}, Single(1)}).empty());
    BOOST_CHECK(node::PQCandidateFields({Key(1), Sig(1), Single(1)}).empty());
    BOOST_CHECK(node::PQCandidateFields({valtype(MLDSA65_SIGNATURE_SIZE), Key(1), Single(1)}).empty());

    // The dual-path script: only its ML-DSA branch.
    BOOST_CHECK(node::PQCandidateFields({Sig(1), Key(1), valtype{}, DualPath(1)}) == pair);
    BOOST_CHECK(node::PQCandidateFields({valtype(71), valtype(33), valtype{1}, DualPath(1)}).empty());
    BOOST_CHECK(node::PQCandidateFields({Sig(1), Key(1), valtype{1}, DualPath(1)}).empty());
    BOOST_CHECK(node::PQCandidateFields({Sig(1), Key(1), DualPath(1)}).empty());
    BOOST_CHECK(node::PQCandidateFields({Sig(1), Key(1), valtype{}, valtype{}, DualPath(1)}).empty());

    // The multisignature script: signers found from the top of the stack down.
    const valtype two_of_three{Multisig(3, 2)};
    // Keys 0 and 2 sign: bottom to top sig2 key2 01, empty, sig0 key0 01.
    BOOST_CHECK(node::PQCandidateFields(MultisigStack(3, {0, 2}, two_of_three)) ==
                (Fields{{0, PQ_KIND_SIGNATURE}, {1, PQ_KIND_PUBKEY}, {4, PQ_KIND_SIGNATURE}, {5, PQ_KIND_PUBKEY}}));
    BOOST_CHECK(node::PQCandidateFields(MultisigStack(3, {1, 2}, two_of_three)) ==
                (Fields{{0, PQ_KIND_SIGNATURE}, {1, PQ_KIND_PUBKEY}, {3, PQ_KIND_SIGNATURE}, {4, PQ_KIND_PUBKEY}}));
    // One signer too few or too many, a selector that is not 01, an extra element.
    BOOST_CHECK(node::PQCandidateFields(MultisigStack(3, {0}, two_of_three)).empty());
    BOOST_CHECK(node::PQCandidateFields(MultisigStack(3, {0, 1, 2}, two_of_three)).empty());
    auto stack{MultisigStack(3, {0, 2}, two_of_three)};
    stack[2] = {2};
    BOOST_CHECK(node::PQCandidateFields(stack).empty());
    stack = MultisigStack(3, {0, 2}, two_of_three);
    stack.insert(stack.begin(), valtype{});
    BOOST_CHECK(node::PQCandidateFields(stack).empty());
    // 20 keys is the most, hashes are distinct, and M over 16 has its own encoding.
    BOOST_CHECK_EQUAL(node::PQCandidateFields(MultisigStack(20, {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16}, Multisig(20, 17))).size(), 34U);
    BOOST_CHECK(node::PQCandidateFields(MultisigStack(21, {0}, Multisig(21, 1))).empty());
    BOOST_CHECK(node::PQCandidateFields(MultisigStack(3, {0, 2}, Multisig(3, 2, /*repeat=*/true))).empty());
    BOOST_CHECK(node::PQCandidateFields(MultisigStack(3, {0, 1, 2}, Multisig(3, 4))).empty());

    // Any other script keeps everything, also one as long as a public key or with elements of those sizes.
    BOOST_CHECK(node::PQCandidateFields({Sig(1), Key(1), ToByteVector(CScript() << OP_DROP << Hash32(1) << OP_CHECKSIG)}).empty());
    BOOST_CHECK(node::PQCandidateFields({Sig(1), Key(1), Key(3)}).empty());
    BOOST_CHECK(node::PQCandidateFields({}).empty());
}

// ST5, ST6, ST7: the records and their sizes
BOOST_AUTO_TEST_CASE(split_and_join)
{
    const CBlock block{TestBlock()};
    const std::vector<uint8_t> raw{Serialize(block)};
    const std::vector<PQField> fields{Scan(block)};
    // One pair in the first transaction, two in the multisignature spend.
    BOOST_REQUIRE_EQUAL(fields.size(), 6U);

    const auto records{node::PQSplitBlock(raw, block, fields)};
    BOOST_REQUIRE(records);
    const size_t pairs{3}, affected{2}, kept_stream{raw.size() - 5261 * pairs};
    BOOST_CHECK_EQUAL(records->kept.size(), 148 + 34 * pairs + 36 * affected + kept_stream);
    BOOST_CHECK_EQUAL(records->body.size(), 72 + 5261 * pairs);
    BOOST_CHECK_EQUAL(raw.size() - records->kept.size(), 5227 * pairs - 148 - 36 * affected);

    std::string error;
    const auto joined{node::PQJoinBlock(records->kept, records->body, error)};
    BOOST_REQUIRE_MESSAGE(joined, error);
    BOOST_CHECK(*joined == raw);

    const auto info{node::PQParseKept(records->kept, error)};
    BOOST_REQUIRE_MESSAGE(info, error);
    BOOST_CHECK(info->block_hash == block.GetHash());
    BOOST_CHECK_EQUAL(info->original_size, raw.size());
    BOOST_CHECK_EQUAL(info->directory.size(), 6U);
    BOOST_REQUIRE_EQUAL(info->wtxids.size(), 2U);
    BOOST_CHECK(info->wtxids[0] == std::make_pair(uint32_t{1}, block.vtx[1]->GetWitnessHash().ToUint256()));
    BOOST_CHECK(info->wtxids[1] == std::make_pair(uint32_t{2}, block.vtx[2]->GetWitnessHash().ToUint256()));
    for (const auto& entry : info->directory) {
        // Offsets point at the body, and a signature's hash type byte stays behind.
        const auto& element{block.vtx[entry.field.tx]->vin[entry.field.input].scriptWitness.stack[entry.field.stack]};
        BOOST_CHECK(std::equal(element.begin(), element.begin() + node::PQBodySize(entry.field.kind), raw.begin() + entry.offset));
    }

    // The layout with zero bytes parses to the same transaction ids, scripts and ordinary elements.
    CBlock layout;
    SpanReader{node::PQZeroFilled(*info)} >> TX_WITH_WITNESS(layout);
    BOOST_CHECK(layout.GetHash() == block.GetHash());
    BOOST_CHECK(layout.vtx[1]->GetHash() == block.vtx[1]->GetHash());
    BOOST_CHECK(layout.vtx[1]->GetWitnessHash() != block.vtx[1]->GetWitnessHash());
    BOOST_CHECK(layout.vtx[1]->vin[0].scriptWitness.stack[2] == Single(1));
    BOOST_CHECK(layout.vtx[1]->vin[0].scriptWitness.stack[0].back() == SIGHASH_ALL);
    BOOST_CHECK(layout.vtx[1]->vin[1].scriptWitness.stack == block.vtx[1]->vin[1].scriptWitness.stack);
    BOOST_CHECK(layout.vtx[1]->vin[2].scriptWitness.stack == block.vtx[1]->vin[2].scriptWitness.stack);
    BOOST_CHECK(layout.vtx[0]->GetWitnessHash() == block.vtx[0]->GetWitnessHash());

    // A complete block gives back the body record, and only the original block does.
    const auto body{node::PQBodyFromBlock(records->kept, raw, error)};
    BOOST_REQUIRE_MESSAGE(body, error);
    BOOST_CHECK(*body == records->body);
    std::vector<uint8_t> other{raw};
    other[raw.size() - 5000] ^= 1;
    BOOST_CHECK(!node::PQBodyFromBlock(records->kept, other, error));
    other = raw;
    other.push_back(0);
    BOOST_CHECK(!node::PQBodyFromBlock(records->kept, other, error));
}

// ST3: only fields that name a key or signature of the block
BOOST_AUTO_TEST_CASE(locate_fields)
{
    const CBlock block{TestBlock()};
    const std::vector<uint8_t> raw{Serialize(block)};
    const auto split{[&](std::vector<PQField> fields) { return node::PQSplitBlock(raw, block, fields).has_value(); }};

    BOOST_CHECK(split({{1, 0, 0, PQ_KIND_SIGNATURE}, {1, 0, 1, PQ_KIND_PUBKEY}}));
    BOOST_CHECK(!split({}));
    // The coinbase, also when its witness element has the size of a key.
    BOOST_CHECK(!split({{0, 0, 0, PQ_KIND_PUBKEY}}));
    {
        CBlock with_key{TestBlock()};
        CMutableTransaction coinbase{*with_key.vtx[0]};
        coinbase.vin[0].scriptWitness.stack = {Key(9)};
        with_key.vtx[0] = MakeTransactionRef(coinbase);
        const std::vector<uint8_t> with_key_raw{Serialize(with_key)};
        BOOST_CHECK(!node::PQSplitBlock(with_key_raw, with_key, std::vector<PQField>{{0, 0, 0, PQ_KIND_PUBKEY}}));
        BOOST_CHECK(node::PQSplitBlock(with_key_raw, with_key, Scan(with_key)));
        // A record that names the coinbase does not parse either.
        auto records{node::PQSplitBlock(with_key_raw, with_key, Scan(with_key))};
        std::vector<uint8_t> kept{records->kept};
        WriteLE32(&kept[116], 0);
        std::string error;
        BOOST_CHECK(!node::PQParseKept(Resealed(kept), error));
    }
    // A missing transaction, input or element.
    BOOST_CHECK(!split({{3, 0, 0, PQ_KIND_SIGNATURE}}));
    BOOST_CHECK(!split({{1, 3, 0, PQ_KIND_SIGNATURE}}));
    BOOST_CHECK(!split({{1, 0, 3, PQ_KIND_SIGNATURE}}));
    // The wrong kind for the element, an unknown kind, an element of another size.
    BOOST_CHECK(!split({{1, 0, 0, PQ_KIND_PUBKEY}}));
    BOOST_CHECK(!split({{1, 0, 0, 3}}));
    BOOST_CHECK(!split({{1, 0, 2, PQ_KIND_PUBKEY}}));
    BOOST_CHECK(!split({{1, 2, 0, PQ_KIND_SIGNATURE}}));
    // Out of order, or twice.
    BOOST_CHECK(!split({{1, 0, 1, PQ_KIND_PUBKEY}, {1, 0, 0, PQ_KIND_SIGNATURE}}));
    BOOST_CHECK(!split({{1, 0, 0, PQ_KIND_SIGNATURE}, {1, 0, 0, PQ_KIND_SIGNATURE}}));
    // A serialization of another block.
    std::vector<uint8_t> other{raw};
    other[raw.size() - 5000] ^= 1;
    BOOST_CHECK(!node::PQSplitBlock(other, block, Scan(block)));
}

// ST7, B03: damaged records are rejected
BOOST_AUTO_TEST_CASE(damaged_records)
{
    const CBlock block{TestBlock()};
    const std::vector<uint8_t> raw{Serialize(block)};
    const auto records{node::PQSplitBlock(raw, block, Scan(block))};
    BOOST_REQUIRE(records);
    const std::vector<uint8_t>& kept{records->kept};
    const std::vector<uint8_t>& body{records->body};
    BOOST_REQUIRE(Joins(kept, body));

    const auto changed{[](std::vector<uint8_t> record, size_t pos, bool reseal) {
        record[pos] ^= 1;
        return reseal ? Resealed(record) : record;
    }};
    // A flipped bit anywhere, with the record checksum left as it was.
    for (const size_t pos : {size_t{0}, size_t{10}, size_t{40}, size_t{60}, size_t{120}, size_t{300}, kept.size() - 1}) {
        BOOST_CHECK(!Joins(changed(kept, pos, false), body));
    }
    for (const size_t pos : {size_t{0}, size_t{10}, size_t{38}, size_t{100}, body.size() - 1}) {
        BOOST_CHECK(!Joins(kept, changed(body, pos, false)));
    }
    // Truncated or extended.
    BOOST_CHECK(!Joins({kept.begin(), kept.end() - 1}, body));
    BOOST_CHECK(!Joins(kept, {body.begin(), body.end() - 1}));
    BOOST_CHECK(!Joins(kept, {}));
    BOOST_CHECK(!Joins({}, body));

    // With the record checksum recomputed, the other checks have to catch the change.
    const size_t directory{116}, entry{17};
    BOOST_CHECK(!Joins(changed(kept, 36, true), body));                    // original length
    BOOST_CHECK(!Joins(changed(kept, 40, true), body));                    // kept length
    BOOST_CHECK(!Joins(changed(kept, 44, true), body));                    // number of bodies
    BOOST_CHECK(!Joins(changed(kept, 52, true), body));                    // hash of the block
    BOOST_CHECK(!Joins(changed(kept, 84, true), body));                    // hash of the bodies
    BOOST_CHECK(!Joins(changed(kept, directory + 16, true), body));        // kind
    BOOST_CHECK(!Joins(changed(kept, directory + 12, true), body));        // offset: other bytes moved
    BOOST_CHECK(!Joins(changed(kept, 4, true), body));                     // block hash
    BOOST_CHECK(!Joins(changed(kept, kept.size() - 40, true), body));      // kept stream
    BOOST_CHECK(!Joins(kept, changed(body, 4, true)));                     // body record of another block
    BOOST_CHECK(!Joins(kept, changed(body, 36, true)));                    // body length
    BOOST_CHECK(!Joins(kept, changed(body, 100, true)));                   // a body

    // Directory offsets out of the block, descending, or overlapping.
    std::vector<uint8_t> bad{kept};
    WriteLE32(&bad[directory + 12], raw.size());
    BOOST_CHECK(!Joins(Resealed(bad), body));
    bad = kept;
    WriteLE32(&bad[directory + entry + 12], ReadLE32(&kept[directory + 12]));
    BOOST_CHECK(!Joins(Resealed(bad), body));
    bad = kept;
    WriteLE32(&bad[directory + 12], 10);
    BOOST_CHECK(!Joins(Resealed(bad), body));

    // Bodies in another order, with a valid checksum of the body record.
    std::vector<uint8_t> reordered{body.begin(), body.begin() + 40};
    reordered.insert(reordered.end(), body.begin() + 40 + MLDSA65_SIGNATURE_SIZE, body.begin() + 40 + 5261);
    reordered.insert(reordered.end(), body.begin() + 40, body.begin() + 40 + MLDSA65_SIGNATURE_SIZE);
    reordered.insert(reordered.end(), body.begin() + 40 + 5261, body.end());
    BOOST_REQUIRE_EQUAL(reordered.size(), body.size());
    BOOST_CHECK(!Joins(kept, Resealed(reordered)));

    // The records of another block.
    CBlock second{TestBlock()};
    second.nTime = 2;
    const auto other{node::PQSplitBlock(Serialize(second), second, Scan(second))};
    BOOST_REQUIRE(other);
    BOOST_CHECK(Joins(other->kept, other->body));
    BOOST_CHECK(!Joins(kept, other->body));
    BOOST_CHECK(!Joins(other->kept, body));
}

BOOST_AUTO_TEST_SUITE_END()
