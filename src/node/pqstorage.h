// Copyright (c) 2026 The Bitcoin Purity developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_NODE_PQSTORAGE_H
#define BITCOIN_NODE_PQSTORAGE_H

#include <serialize.h>
#include <uint256.h>

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

class CBlock;

/** Record formats and field identification of the post-quantum witness
 *  storage mode, doc/purity-pqc-witness-storage.md. Nothing here touches the
 *  disk or the chain state. */
namespace node {

//! Kinds of movable bodies (ST5).
inline constexpr uint8_t PQ_KIND_SIGNATURE{1};
inline constexpr uint8_t PQ_KIND_PUBKEY{2};

/** A witness element whose body may be moved out of a block: transaction,
 *  input and witness stack index, and the kind. */
struct PQField {
    uint32_t tx{0};
    uint32_t input{0};
    uint32_t stack{0};
    uint8_t kind{0};

    friend bool operator==(const PQField&, const PQField&) = default;
    SERIALIZE_METHODS(PQField, obj) { READWRITE(obj.tx, obj.input, obj.stack, obj.kind); }
};

//! A field with the offset of its body in the serialized block.
struct PQDirectoryEntry {
    PQField field;
    uint32_t offset{0};
};

/** Candidate scan of one witness stack (ST3): the stack indexes and kinds of
 *  the signature and public key bodies when the stack is exactly a spend of
 *  the single-signature script, of the ML-DSA branch of the dual-path script,
 *  or of the multisignature script. Empty otherwise. The result says nothing
 *  about whether the input is valid. */
std::vector<std::pair<uint32_t, uint8_t>> PQCandidateFields(const std::vector<std::vector<unsigned char>>& stack);

//! Number of bytes moved out for a body of the given kind, 0 for an unknown kind.
uint32_t PQBodySize(uint8_t kind);

/** Locate the given fields in the serialization of the block. Returns nothing
 *  unless every field names a witness element of the right size, the fields
 *  are in block order without repetition, and no field is in the coinbase. */
std::optional<std::vector<PQDirectoryEntry>> PQLocateFields(const CBlock& block, std::span<const PQField> fields);

//! The two records made from one block.
struct PQSplitRecords {
    std::vector<uint8_t> kept; //!< PQB1
    std::vector<uint8_t> body; //!< PQW1
};

/** Split the serialized block `raw`, which must be the serialization of
 *  `block`, at the given fields (ST5, ST6). Returns nothing if the fields
 *  cannot be located or there are none. */
std::optional<PQSplitRecords> PQSplitBlock(std::span<const uint8_t> raw, const CBlock& block, std::span<const PQField> fields);

//! What a PQB1 record says about its block.
struct PQKeptInfo {
    uint256 block_hash;
    uint32_t original_size{0};
    uint32_t kept_size{0};
    uint256 block_sha256;
    uint256 body_sha256;
    std::vector<PQDirectoryEntry> directory;
    std::vector<std::pair<uint32_t, uint256>> wtxids; //!< transaction index and original wtxid
    std::span<const uint8_t> kept_stream;             //!< points into the record
};

/** Parse and check a PQB1 record (ST7): magic, lengths, record checksum, kinds
 *  and a strictly ascending directory inside the block. On failure `error`
 *  says why. */
std::optional<PQKeptInfo> PQParseKept(std::span<const uint8_t> kept, std::string& error);

/** Reassemble the block from its two records and check it against every
 *  stored hash, including the block hash of its header. */
std::optional<std::vector<uint8_t>> PQJoinBlock(std::span<const uint8_t> kept, std::span<const uint8_t> body, std::string& error);

/** Make the PQW1 record for a complete block that is offered for a PQB1
 *  record whose bodies were deleted. The block has to be byte for byte the
 *  one the record was made from. */
std::optional<std::vector<uint8_t>> PQBodyFromBlock(std::span<const uint8_t> kept, std::span<const uint8_t> raw, std::string& error);

/** The kept stream with zero bytes in place of the moved bodies: the size and
 *  layout of the original block, for parsing only. Never to be served. */
std::vector<uint8_t> PQZeroFilled(const PQKeptInfo& info);

} // namespace node

#endif // BITCOIN_NODE_PQSTORAGE_H
