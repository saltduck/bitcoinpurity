// Copyright (c) 2026 The Bitcoin Purity developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <node/pqstorage.h>

#include <consensus/consensus.h>
#include <crypto/common.h>
#include <crypto/mldsa65.h>
#include <crypto/sha256.h>
#include <hash.h>
#include <primitives/block.h>
#include <primitives/transaction.h>
#include <script/interpreter.h>
#include <script/script.h>

#include <algorithm>
#include <array>
#include <set>
#include <tuple>

namespace node {
namespace {

using valtype = std::vector<unsigned char>;

constexpr size_t HEADER_SIZE{80};
constexpr size_t KEPT_FIXED_SIZE{116};   //!< PQB1 up to the directory
constexpr size_t KEPT_OVERHEAD{148};     //!< PQB1 without directory, wtxids and kept stream
constexpr size_t DIRECTORY_ENTRY_SIZE{17};
constexpr size_t WTXID_ENTRY_SIZE{36};
constexpr size_t BODY_OVERHEAD{72};      //!< PQW1 without the bodies
constexpr size_t SIG_ELEMENT_SIZE{MLDSA65_SIGNATURE_SIZE + 1};
constexpr std::array<uint8_t, 4> KEPT_MAGIC{'P', 'Q', 'B', '1'};
constexpr std::array<uint8_t, 4> BODY_MAGIC{'P', 'Q', 'W', '1'};

uint256 SingleSHA256(std::span<const uint8_t> data)
{
    uint256 result;
    CSHA256().Write(data.data(), data.size()).Finalize(result.begin());
    return result;
}

void Append(std::vector<uint8_t>& out, std::span<const uint8_t> data) { out.insert(out.end(), data.begin(), data.end()); }

void AppendLE32(std::vector<uint8_t>& out, uint32_t value)
{
    out.resize(out.size() + 4);
    WriteLE32(&out[out.size() - 4], value);
}

//! The dual-path script: OP_IF OP_DUP OP_HASH160 <20> OP_EQUALVERIFY OP_CHECKSIG OP_ELSE <32> OP_CHECKSIG OP_ENDIF
bool IsDualPathScript(const valtype& s)
{
    return s.size() == 62 && s[0] == OP_IF && s[1] == OP_DUP && s[2] == OP_HASH160 && s[3] == 20 &&
           s[24] == OP_EQUALVERIFY && s[25] == OP_CHECKSIG && s[26] == OP_ELSE && s[27] == 32 &&
           s[60] == OP_CHECKSIG && s[61] == OP_ENDIF;
}

/** The multisignature script of doc/purity-pqc-consensus.md section 13 with
 *  distinct hashes and at most 20 keys. Returns the number of keys and M. */
std::optional<std::pair<size_t, size_t>> ParseMultisigScript(const valtype& s)
{
    static constexpr size_t UNIT{39};
    if (s.size() < 2 + UNIT + 3 || s[0] != OP_0 || s[1] != OP_TOALTSTACK) return std::nullopt;
    size_t pos{2};
    std::set<std::span<const unsigned char>, decltype([](auto a, auto b) { return std::ranges::lexicographical_compare(a, b); })> hashes;
    while (pos + UNIT <= s.size() && s[pos] == OP_IF) {
        if (s[pos + 1] != 32 || s[pos + 34] != OP_CHECKSIGVERIFY || s[pos + 35] != OP_FROMALTSTACK ||
            s[pos + 36] != OP_1ADD || s[pos + 37] != OP_TOALTSTACK || s[pos + 38] != OP_ENDIF) return std::nullopt;
        if (!hashes.insert(std::span{s}.subspan(pos + 2, 32)).second) return std::nullopt;
        pos += UNIT;
    }
    const size_t n{hashes.size()};
    if (n < 1 || n > 20 || pos >= s.size() || s[pos] != OP_FROMALTSTACK) return std::nullopt;
    ++pos;
    size_t m{0};
    if (s.size() == pos + 2 && s[pos] >= OP_1 && s[pos] <= OP_16) {
        m = s[pos] - (OP_1 - 1);
        pos += 1;
    } else if (s.size() == pos + 3 && s[pos] == 1 && s[pos + 1] >= 17 && s[pos + 1] <= 20) {
        m = s[pos + 1];
        pos += 2;
    } else {
        return std::nullopt;
    }
    if (s[pos] != OP_NUMEQUAL || m > n) return std::nullopt;
    return std::make_pair(n, m);
}

} // namespace

uint32_t PQBodySize(uint8_t kind)
{
    switch (kind) {
    case PQ_KIND_SIGNATURE: return MLDSA65_SIGNATURE_SIZE;
    case PQ_KIND_PUBKEY: return MLDSA65_PUBKEY_SIZE;
    default: return 0;
    }
}

std::vector<std::pair<uint32_t, uint8_t>> PQCandidateFields(const std::vector<valtype>& stack)
{
    using Fields = std::vector<std::pair<uint32_t, uint8_t>>;
    if (stack.size() < 3) return {};
    const valtype& script{stack.back()};
    const size_t args{stack.size() - 1};
    const auto is_pair{[&](size_t sig) { return stack[sig].size() == SIG_ELEMENT_SIZE && stack[sig + 1].size() == MLDSA65_PUBKEY_SIZE; }};

    if (IsPQCSingleScript(script)) {
        return args == 2 && is_pair(0) ? Fields{{0, PQ_KIND_SIGNATURE}, {1, PQ_KIND_PUBKEY}} : Fields{};
    }
    if (IsDualPathScript(script)) {
        return args == 3 && is_pair(0) && stack[2].empty() ? Fields{{0, PQ_KIND_SIGNATURE}, {1, PQ_KIND_PUBKEY}} : Fields{};
    }
    const auto multisig{ParseMultisigScript(script)};
    if (!multisig) return {};
    // From the top of the stack down, one key at a time: a signer gives
    // signature, key and 01, any other key an empty element.
    Fields fields;
    size_t next{args}, signers{0};
    for (size_t key{0}; key < multisig->first; ++key) {
        if (next == 0) return {};
        const valtype& selector{stack[next - 1]};
        if (selector.empty()) {
            --next;
        } else if (selector.size() == 1 && selector[0] == 1 && next >= 3 && is_pair(next - 3)) {
            fields.emplace_back(next - 3, PQ_KIND_SIGNATURE);
            fields.emplace_back(next - 2, PQ_KIND_PUBKEY);
            next -= 3;
            ++signers;
        } else {
            return {};
        }
    }
    if (next != 0 || signers != multisig->second) return {};
    std::ranges::sort(fields);
    return fields;
}

std::optional<std::vector<PQDirectoryEntry>> PQLocateFields(const CBlock& block, std::span<const PQField> fields)
{
    std::vector<PQDirectoryEntry> directory;
    directory.reserve(fields.size());
    uint64_t tx_offset{HEADER_SIZE + GetSizeOfCompactSize(block.vtx.size())};
    size_t next_tx{0};
    const PQField* previous{nullptr};
    for (const PQField& field : fields) {
        if (previous && std::tie(field.tx, field.input, field.stack) <= std::tie(previous->tx, previous->input, previous->stack)) return std::nullopt;
        previous = &field;
        if (field.tx == 0 || field.tx >= block.vtx.size()) return std::nullopt;
        for (; next_tx < field.tx; ++next_tx) tx_offset += GetSerializeSize(TX_WITH_WITNESS(*block.vtx[next_tx]));
        const CTransaction& tx{*block.vtx[field.tx]};
        if (!tx.HasWitness() || field.input >= tx.vin.size()) return std::nullopt;
        const auto& stack{tx.vin[field.input].scriptWitness.stack};
        if (field.stack >= stack.size()) return std::nullopt;
        const uint32_t body_size{PQBodySize(field.kind)};
        if (body_size == 0 || stack[field.stack].size() != body_size + (field.kind == PQ_KIND_SIGNATURE ? 1 : 0)) return std::nullopt;

        // Version, marker and flag, inputs and outputs come before the witnesses.
        uint64_t offset{tx_offset + 4 + 2 + GetSerializeSize(tx.vin) + GetSerializeSize(tx.vout)};
        for (size_t i{0}; i < field.input; ++i) offset += GetSerializeSize(tx.vin[i].scriptWitness.stack);
        offset += GetSizeOfCompactSize(stack.size());
        for (size_t j{0}; j < field.stack; ++j) offset += GetSizeOfCompactSize(stack[j].size()) + stack[j].size();
        offset += GetSizeOfCompactSize(stack[field.stack].size());
        if (offset + body_size > MAX_BLOCK_SERIALIZED_SIZE) return std::nullopt;
        directory.push_back({field, static_cast<uint32_t>(offset)});
    }
    return directory;
}

std::optional<PQSplitRecords> PQSplitBlock(std::span<const uint8_t> raw, const CBlock& block, std::span<const PQField> fields)
{
    const auto directory{PQLocateFields(block, fields)};
    if (!directory || directory->empty() || raw.size() < HEADER_SIZE || raw.size() > MAX_BLOCK_SERIALIZED_SIZE) return std::nullopt;

    std::vector<uint8_t> kept_stream, bodies;
    kept_stream.reserve(raw.size());
    size_t pos{0};
    for (const PQDirectoryEntry& entry : *directory) {
        const uint32_t size{PQBodySize(entry.field.kind)};
        if (entry.offset < pos || entry.offset + size > raw.size()) return std::nullopt;
        // The located element has to be what the serialized block holds there.
        const auto& element{block.vtx[entry.field.tx]->vin[entry.field.input].scriptWitness.stack[entry.field.stack]};
        if (!std::equal(element.begin(), element.begin() + size, raw.begin() + entry.offset)) return std::nullopt;
        Append(kept_stream, raw.subspan(pos, entry.offset - pos));
        Append(bodies, raw.subspan(entry.offset, size));
        pos = entry.offset + size;
    }
    Append(kept_stream, raw.subspan(pos));

    std::vector<uint32_t> affected;
    for (const PQDirectoryEntry& entry : *directory) {
        if (affected.empty() || affected.back() != entry.field.tx) affected.push_back(entry.field.tx);
    }
    const uint256 block_hash{Hash(raw.first(HEADER_SIZE))};

    PQSplitRecords records;
    std::vector<uint8_t>& kept{records.kept};
    kept.reserve(KEPT_OVERHEAD + DIRECTORY_ENTRY_SIZE * directory->size() + WTXID_ENTRY_SIZE * affected.size() + kept_stream.size());
    Append(kept, KEPT_MAGIC);
    Append(kept, block_hash);
    AppendLE32(kept, raw.size());
    AppendLE32(kept, kept_stream.size());
    AppendLE32(kept, directory->size());
    AppendLE32(kept, affected.size());
    Append(kept, SingleSHA256(raw));
    Append(kept, SingleSHA256(bodies));
    for (const PQDirectoryEntry& entry : *directory) {
        AppendLE32(kept, entry.field.tx);
        AppendLE32(kept, entry.field.input);
        AppendLE32(kept, entry.field.stack);
        AppendLE32(kept, entry.offset);
        kept.push_back(entry.field.kind);
    }
    for (const uint32_t tx : affected) {
        AppendLE32(kept, tx);
        Append(kept, block.vtx[tx]->GetWitnessHash().ToUint256());
    }
    Append(kept, kept_stream);
    Append(kept, SingleSHA256(kept));

    std::vector<uint8_t>& body{records.body};
    body.reserve(BODY_OVERHEAD + bodies.size());
    Append(body, BODY_MAGIC);
    Append(body, block_hash);
    AppendLE32(body, bodies.size());
    Append(body, bodies);
    Append(body, SingleSHA256(body));
    return records;
}

std::optional<PQKeptInfo> PQParseKept(std::span<const uint8_t> kept, std::string& error)
{
    const auto fail{[&](const char* why) { error = why; return std::nullopt; }};
    if (kept.size() < KEPT_OVERHEAD || !std::ranges::equal(kept.first(4), KEPT_MAGIC)) return fail("not a PQB1 record");
    if (SingleSHA256(kept.first(kept.size() - 32)) != uint256{kept.last(32)}) return fail("PQB1 checksum");

    PQKeptInfo info;
    info.block_hash = uint256{kept.subspan(4, 32)};
    info.original_size = ReadLE32(&kept[36]);
    info.kept_size = ReadLE32(&kept[40]);
    const uint64_t entries{ReadLE32(&kept[44])}, affected{ReadLE32(&kept[48])};
    info.block_sha256 = uint256{kept.subspan(52, 32)};
    info.body_sha256 = uint256{kept.subspan(84, 32)};
    if (info.original_size > MAX_BLOCK_SERIALIZED_SIZE || info.kept_size > info.original_size) return fail("PQB1 lengths");
    if (entries == 0 || affected == 0 || affected > entries) return fail("PQB1 counts");
    if (kept.size() != KEPT_OVERHEAD + DIRECTORY_ENTRY_SIZE * entries + WTXID_ENTRY_SIZE * affected + info.kept_size) return fail("PQB1 length");

    uint64_t end{HEADER_SIZE + 1}, moved{0};
    const uint8_t* p{&kept[KEPT_FIXED_SIZE]};
    for (uint64_t i{0}; i < entries; ++i, p += DIRECTORY_ENTRY_SIZE) {
        const PQDirectoryEntry entry{{ReadLE32(p), ReadLE32(p + 4), ReadLE32(p + 8), p[16]}, ReadLE32(p + 12)};
        const uint32_t size{PQBodySize(entry.field.kind)};
        if (size == 0 || entry.field.tx == 0) return fail("PQB1 directory entry");
        // Strictly ascending by offset, without overlap, inside the block.
        if (entry.offset < end || uint64_t{entry.offset} + size > info.original_size) return fail("PQB1 directory offsets");
        end = uint64_t{entry.offset} + size;
        moved += size;
        info.directory.push_back(entry);
    }
    if (moved != info.original_size - info.kept_size) return fail("PQB1 moved size");
    for (uint64_t i{0}; i < affected; ++i, p += WTXID_ENTRY_SIZE) {
        const uint32_t tx{ReadLE32(p)};
        if (!info.wtxids.empty() && tx <= info.wtxids.back().first) return fail("PQB1 wtxid order");
        info.wtxids.emplace_back(tx, uint256{std::span{p + 4, 32}});
    }
    info.kept_stream = kept.subspan(KEPT_FIXED_SIZE + DIRECTORY_ENTRY_SIZE * entries + WTXID_ENTRY_SIZE * affected, info.kept_size);
    return info;
}

//! Put the bodies back into the kept stream.
static std::vector<uint8_t> Reassemble(const PQKeptInfo& info, std::span<const uint8_t> bodies)
{
    std::vector<uint8_t> raw;
    raw.reserve(info.original_size);
    size_t kept_pos{0}, body_pos{0};
    for (const PQDirectoryEntry& entry : info.directory) {
        const uint32_t size{PQBodySize(entry.field.kind)};
        const size_t gap{entry.offset - raw.size()};
        Append(raw, info.kept_stream.subspan(kept_pos, gap));
        kept_pos += gap;
        if (bodies.empty()) {
            raw.resize(raw.size() + size);
        } else {
            Append(raw, bodies.subspan(body_pos, size));
        }
        body_pos += size;
    }
    Append(raw, info.kept_stream.subspan(kept_pos));
    return raw;
}

std::optional<std::vector<uint8_t>> PQJoinBlock(std::span<const uint8_t> kept, std::span<const uint8_t> body, std::string& error)
{
    const auto fail{[&](const char* why) { error = why; return std::nullopt; }};
    const auto info{PQParseKept(kept, error)};
    if (!info) return std::nullopt;
    const size_t bodies_size{info->original_size - info->kept_size};
    if (body.size() != BODY_OVERHEAD + bodies_size || !std::ranges::equal(body.first(4), BODY_MAGIC)) return fail("not the PQW1 record of this block");
    if (SingleSHA256(body.first(body.size() - 32)) != uint256{body.last(32)}) return fail("PQW1 checksum");
    if (uint256{body.subspan(4, 32)} != info->block_hash || ReadLE32(&body[36]) != bodies_size) return fail("PQW1 of another block");
    const auto bodies{body.subspan(40, bodies_size)};
    if (SingleSHA256(bodies) != info->body_sha256) return fail("PQW1 bodies");

    std::vector<uint8_t> raw{Reassemble(*info, bodies)};
    if (raw.size() != info->original_size || SingleSHA256(raw) != info->block_sha256) return fail("reassembled block");
    if (Hash(std::span{raw}.first(HEADER_SIZE)) != info->block_hash) return fail("block hash");
    return raw;
}

std::optional<std::vector<uint8_t>> PQBodyFromBlock(std::span<const uint8_t> kept, std::span<const uint8_t> raw, std::string& error)
{
    const auto fail{[&](const char* why) { error = why; return std::nullopt; }};
    const auto info{PQParseKept(kept, error)};
    if (!info) return std::nullopt;
    if (raw.size() != info->original_size || SingleSHA256(raw) != info->block_sha256) return fail("not the original block");
    if (Hash(raw.first(HEADER_SIZE)) != info->block_hash) return fail("block hash");

    std::vector<uint8_t> body;
    Append(body, BODY_MAGIC);
    Append(body, info->block_hash);
    AppendLE32(body, info->original_size - info->kept_size);
    for (const PQDirectoryEntry& entry : info->directory) Append(body, raw.subspan(entry.offset, PQBodySize(entry.field.kind)));
    if (SingleSHA256(std::span{body}.subspan(40)) != info->body_sha256) return fail("bodies");
    Append(body, SingleSHA256(body));
    return body;
}

std::vector<uint8_t> PQZeroFilled(const PQKeptInfo& info)
{
    return Reassemble(info, {});
}

} // namespace node
