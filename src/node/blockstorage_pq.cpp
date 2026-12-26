// Copyright (c) 2026 The Bitcoin Purity developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

// The post-quantum witness storage mode of the block manager,
// doc/purity-pqc-witness-storage.md. Record formats are in node/pqstorage.

#include <node/blockstorage.h>

#include <chain.h>
#include <crypto/sha256.h>
#include <dbwrapper.h>
#include <flatfile.h>
#include <logging.h>
#include <node/pqstorage.h>
#include <primitives/block.h>
#include <primitives/transaction.h>
#include <streams.h>
#include <sync.h>
#include <tinyformat.h>
#include <util/fs.h>
#include <util/fs_helpers.h>
#include <util/strencodings.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <map>
#include <set>

namespace kernel {
static constexpr uint8_t DB_PQ_RECORD{'q'};
static constexpr uint8_t DB_PQ_ENTRY{'Q'};

bool BlockTreeDB::WritePQRecords(const std::map<uint256, std::vector<node::PQField>>& records)
{
    CDBBatch batch(*this);
    for (const auto& [hash, fields] : records) batch.Write(std::make_pair(DB_PQ_RECORD, hash), fields);
    return WriteBatch(batch, true);
}

bool BlockTreeDB::ReadPQRecord(const uint256& block_hash, std::vector<node::PQField>& fields)
{
    return Read(std::make_pair(DB_PQ_RECORD, block_hash), fields);
}

bool BlockTreeDB::WritePQEntries(const std::map<uint256, node::PQBlockEntry>& entries, const std::vector<uint256>& erase)
{
    CDBBatch batch(*this);
    for (const auto& [hash, entry] : entries) batch.Write(std::make_pair(DB_PQ_ENTRY, hash), entry);
    for (const uint256& hash : erase) batch.Erase(std::make_pair(DB_PQ_ENTRY, hash));
    return WriteBatch(batch, true);
}

bool BlockTreeDB::LoadPQEntries(std::map<uint256, node::PQBlockEntry>& entries)
{
    std::unique_ptr<CDBIterator> cursor(NewIterator());
    for (cursor->Seek(std::make_pair(DB_PQ_ENTRY, uint256{})); cursor->Valid(); cursor->Next()) {
        std::pair<uint8_t, uint256> key;
        if (!cursor->GetKey(key) || key.first != DB_PQ_ENTRY) break;
        // An entry of another layout does not parse, or parses to another version.
        node::PQBlockEntry& entry{entries[key.second]};
        if (!cursor->GetValue(entry) || entry.version != node::PQBlockEntry::VERSION) {
            LogError("Post-quantum witness storage: the manifest entry of block %s has another format; this datadir was written by other software", key.second.ToString());
            return false;
        }
    }
    return true;
}
} // namespace kernel

namespace node {
namespace {
constexpr const char* KEPT_PREFIX{"blk"};
constexpr const char* BODY_PREFIX{"pqw"};
constexpr const char* FULL_PREFIX{"ful"};

PQBlockState State(const PQBlockEntry& entry) { return static_cast<PQBlockState>(entry.state); }

uint256 SingleSHA256(std::span<const uint8_t> data)
{
    uint256 result;
    CSHA256().Write(data.data(), data.size()).Finalize(result.begin());
    return result;
}

fs::path Tmp(fs::path path) { return path += ".tmp"; }

/** Remove a file that nothing refers to any more. Where a file cannot be removed
 *  while a program has it open, it stays; the manifest decides what is served. */
bool Remove(const fs::path& path)
{
    std::error_code ec;
    const bool removed{fs::remove(path, ec)};
    if (ec) LogWarning("Post-quantum witness storage: cannot remove %s (%s)", fs::PathToString(path), ec.message());
    return removed;
}

/** Whether the fields of a validation record are exactly what the candidate
 *  scan finds in the witnesses they name. */
bool FieldsAreCandidates(const CBlock& block, std::span<const PQField> fields)
{
    std::map<std::pair<uint32_t, uint32_t>, std::vector<std::pair<uint32_t, uint8_t>>> by_input;
    for (const PQField& field : fields) by_input[{field.tx, field.input}].emplace_back(field.stack, field.kind);
    for (const auto& [where, found] : by_input) {
        if (where.first >= block.vtx.size() || where.second >= block.vtx[where.first]->vin.size()) return false;
        if (PQCandidateFields(block.vtx[where.first]->vin[where.second].scriptWitness.stack) != found) return false;
    }
    return true;
}
} // namespace

fs::path BlockManager::PQPath(const char* prefix, int file) const
{
    return m_opts.blocks_dir / "pqv1" / fs::u8path(strprintf("%s%05u.dat", prefix, file));
}

void BlockManager::PQCrashPoint(int point, int file) const
{
    if (m_opts.pq_storage_crash_point != point) return;
    if (m_opts.pq_storage_crash_file >= 0 && m_opts.pq_storage_crash_file != file) return;
    std::cerr << strprintf("Post-quantum witness storage: test crash point %d\n", point) << std::flush;
    std::_Exit(1);
}

BlockManager::PQRead BlockManager::ReadPQFile(const fs::path& path, uint32_t pos, std::span<uint8_t> out) const
{
    AutoFile file{fsbridge::fopen(path, "rb"), m_xor_key};
    if (file.IsNull()) return PQRead::CANNOT_OPEN;
    try {
        file.seek(pos, SEEK_SET);
        file.read(MakeWritableByteSpan(out));
    } catch (const std::exception&) {
        return PQRead::SHORT;
    }
    return PQRead::OK;
}

std::optional<uint32_t> BlockManager::AppendPQFile(const fs::path& path, std::span<const uint8_t> data) const
{
    AutoFile file{fsbridge::fopen(path, fs::exists(path) ? "rb+" : "wb"), m_xor_key};
    if (file.IsNull()) return std::nullopt;
    int64_t pos;
    try {
        file.seek(0, SEEK_END);
        pos = file.tell();
        file.write(MakeByteSpan(data));
    } catch (const std::exception&) {
        (void)file.fclose();
        return std::nullopt;
    }
    const bool committed{file.Commit()};
    if (file.fclose() != 0 || !committed || pos > std::numeric_limits<uint32_t>::max() - int64_t(data.size())) return std::nullopt;
    return static_cast<uint32_t>(pos);
}

uint64_t BlockManager::PQFilesSize() const
{
    uint64_t size{0};
    std::error_code ec;
    const fs::path dir{m_opts.blocks_dir / "pqv1"};
    if (!fs::exists(dir)) return 0;
    for (const auto& item : fs::directory_iterator(dir, ec)) {
        if (!item.is_regular_file(ec)) continue;
        const auto file_size{item.file_size(ec)};
        if (!ec) size += file_size;
    }
    return size;
}

bool BlockManager::WritePQFile(const fs::path& path, std::span<const uint8_t> data) const
{
    AutoFile file{fsbridge::fopen(path, "wb"), m_xor_key};
    if (file.IsNull()) return false;
    try {
        file.write(MakeByteSpan(data));
    } catch (const std::exception&) {
        (void)file.fclose();
        return false;
    }
    const bool committed{file.Commit()};
    return file.fclose() == 0 && committed;
}

void BlockManager::AddPQRecord(const uint256& block_hash, std::vector<PQField> fields)
{
    AssertLockHeld(::cs_main);
    m_pq_pending_records[block_hash] = std::move(fields);
}

std::optional<PQBlockEntry> BlockManager::GetPQEntry(const uint256& block_hash) const
{
    LOCK(m_pq_mutex);
    const auto it{m_pq_blocks.find(block_hash)};
    if (it == m_pq_blocks.end()) return std::nullopt;
    return it->second;
}

bool BlockManager::IsPQPruned(const CBlockIndex& index) const
{
    const auto entry{GetPQEntry(index.GetBlockHash())};
    return entry && State(*entry) == PQBlockState::PRUNED;
}

bool BlockManager::IsPQCorrupt(const CBlockIndex& index) const
{
    LOCK(m_pq_mutex);
    return m_pq_corrupt.contains(index.GetBlockHash());
}

bool BlockManager::HasPQCorrupt() const
{
    LOCK(m_pq_mutex);
    return !m_pq_corrupt.empty();
}

bool BlockManager::HasPQPruned() const
{
    LOCK(m_pq_mutex);
    return std::ranges::any_of(m_pq_blocks, [](const auto& item) { return State(item.second) == PQBlockState::PRUNED; });
}

bool BlockManager::PQStorageLimitsHistory() const
{
    return m_opts.pq_storage_mode == kernel::PQStorageMode::PRUNE || HasPQPruned();
}

bool BlockManager::IsPQConvertedFile(int file) const
{
    LOCK(m_pq_mutex);
    const auto it{m_pq_by_pos.lower_bound({file, 0})};
    return it != m_pq_by_pos.end() && it->first.first == file;
}

void BlockManager::UpdatePQMarker() const
{
    AssertLockHeld(m_pq_mutex);
    // The marker tells startup, before any database is open, that history has gaps.
    const fs::path marker{m_opts.blocks_dir / "pqv1" / "PRUNED"};
    const bool pruned{std::ranges::any_of(m_pq_blocks, [](const auto& item) { return State(item.second) == PQBlockState::PRUNED; })};
    if (pruned && !fs::exists(marker)) {
        if (FILE* file{fsbridge::fopen(marker, "w")}) std::fclose(file);
    } else if (!pruned && fs::exists(marker)) {
        Remove(marker);
    }
}

bool BlockManager::ReadPQEntry(std::vector<uint8_t>& block, const uint256& hash, const PQBlockEntry& entry, std::string& fault) const
{
    // A file that is there and cannot be opened may be a passing condition; only a
    // missing file, a short file or a failed check is a fault of the stored block.
    const auto read{[&](const char* prefix, uint32_t pos, std::span<uint8_t> out, const char* what) {
        const fs::path path{PQPath(prefix, entry.file)};
        const PQRead result{ReadPQFile(path, pos, out)};
        if (result == PQRead::OK) return true;
        if (result == PQRead::SHORT || !fs::exists(path)) {
            fault = strprintf("%s %s", what, result == PQRead::SHORT ? "truncated" : "missing");
        } else {
            LogError("Post-quantum witness storage: cannot open %s to read block %s", fs::PathToString(path), hash.ToString());
        }
        return false;
    }};
    switch (State(entry)) {
    case PQBlockState::COPIED:
        block.resize(entry.kept_size);
        if (!read(FULL_PREFIX, entry.kept_pos, block, "complete copy")) return false;
        // Nothing else says that these are the bytes of this block.
        if (SingleSHA256(block) == entry.block_sha256) return true;
        fault = "complete copy damaged";
        return false;
    case PQBlockState::SPLIT: {
        std::vector<uint8_t> kept(entry.kept_size), body(entry.body_size);
        if (!read(KEPT_PREFIX, entry.kept_pos, kept, "kept record") || !read(BODY_PREFIX, entry.body_pos, body, "body record")) return false;
        auto joined{PQJoinBlock(kept, body, fault)};
        if (!joined) return false;
        // The records are consistent with each other; the manifest says which block they must be.
        if (SingleSHA256(*joined) != entry.block_sha256) {
            fault = "records of another block";
            return false;
        }
        block = std::move(*joined);
        return true;
    }
    case PQBlockState::PRUNED:
        return false;
    }
    return false;
}

bool BlockManager::ReadPQStoredLocked(std::vector<uint8_t>& block, const uint256& hash, const PQBlockEntry& entry) const
{
    AssertLockHeld(m_pq_mutex);
    if (m_pq_corrupt.contains(hash)) return false;
    if (State(entry) == PQBlockState::PRUNED) {
        LogDebug(BCLog::BLOCKSTORAGE, "Block %s is not available: its post-quantum witness data was deleted\n", hash.ToString());
        return false;
    }
    std::string fault;
    if (ReadPQEntry(block, hash, entry, fault)) return true;
    if (fault.empty()) return false;
    // CORRUPT: stop serving the block and say so; neither the block nor a peer is at fault.
    LogError("Post-quantum witness storage: block %s is unreadable (%s); its data is no longer served", hash.ToString(), fault);
    m_pq_corrupt.insert(hash);
    m_pq_corrupt_unsaved.insert(hash);
    return false;
}

BlockManager::PQReadable BlockManager::CheckPQReadable(const CBlockIndex& index) const
{
    AssertLockHeld(::cs_main);
    const uint256 hash{index.GetBlockHash()};
    const auto entry{GetPQEntry(hash)};
    if (!entry) return PQReadable::YES;
    if (State(*entry) == PQBlockState::PRUNED) return PQReadable::NO;
    std::vector<uint8_t> block;
    LOCK(m_pq_mutex);
    if (ReadPQStoredLocked(block, hash, *entry)) return PQReadable::YES;
    return m_pq_corrupt.contains(hash) ? PQReadable::NO : PQReadable::RETRY;
}

bool BlockManager::HasPQBlocks() const
{
    LOCK(m_pq_mutex);
    return !m_pq_blocks.empty();
}

bool BlockManager::SavePQCorruptMarks()
{
    AssertLockHeld(::cs_main);
    std::map<uint256, PQBlockEntry> updates;
    {
        LOCK(m_pq_mutex);
        for (const uint256& hash : m_pq_corrupt_unsaved) {
            const auto it{m_pq_blocks.find(hash)};
            if (it == m_pq_blocks.end() || !m_pq_corrupt.contains(hash)) continue;
            it->second.corrupt = 1;
            updates.emplace(hash, it->second);
        }
        m_pq_corrupt_unsaved.clear();
    }
    return updates.empty() || m_block_tree_db->WritePQEntries(updates, {});
}

bool BlockManager::ReadPQStored(std::vector<uint8_t>& block, const FlatFilePos& pos, bool& handled) const
{
    LOCK(m_pq_mutex);
    const auto it{m_pq_by_pos.find({pos.nFile, pos.nPos})};
    handled = it != m_pq_by_pos.end();
    if (!handled) return false;
    return ReadPQStoredLocked(block, it->second, m_pq_blocks.at(it->second));
}

std::optional<std::vector<uint8_t>> BlockManager::ReadPQKept(const uint256& block_hash) const
{
    LOCK(m_pq_mutex);
    const auto it{m_pq_blocks.find(block_hash)};
    if (it == m_pq_blocks.end() || State(it->second) == PQBlockState::COPIED) return std::nullopt;
    std::vector<uint8_t> kept(it->second.kept_size);
    if (ReadPQFile(PQPath(KEPT_PREFIX, it->second.file), it->second.kept_pos, kept) != PQRead::OK) return std::nullopt;
    return kept;
}

bool BlockManager::LoadPQStorage()
{
    AssertLockHeld(::cs_main);
    std::map<uint256, PQBlockEntry> entries;
    if (!m_block_tree_db->LoadPQEntries(entries)) return false;

    LOCK(m_pq_mutex);
    std::set<int> files, files_with_bodies;
    for (const auto& [hash, entry] : entries) {
        m_pq_by_pos[{entry.file, entry.data_pos}] = hash;
        files.insert(entry.file);
        if (State(entry) == PQBlockState::SPLIT) files_with_bodies.insert(entry.file);
        // The manifest decides whether the complete block is available, whatever
        // the block index said when the process stopped.
        const auto it{m_block_index.find(hash)};
        if (it == m_block_index.end()) continue;
        CBlockIndex& index{it->second};
        const uint32_t status{State(entry) == PQBlockState::PRUNED ? index.nStatus & ~BLOCK_HAVE_DATA : index.nStatus | BLOCK_HAVE_DATA};
        if (index.nStatus != status || index.nFile != entry.file || index.nDataPos != entry.data_pos) {
            index.nStatus = status;
            index.nFile = entry.file;
            index.nDataPos = entry.data_pos;
            m_dirty_blockindex.insert(&index);
        }
    }
    m_pq_blocks = std::move(entries);

    const fs::path dir{m_opts.blocks_dir / "pqv1"};
    for (const int file : files) {
        // A committed manifest replaces the original file, and deleted bodies stay deleted.
        if (Remove(m_block_file_seq.FileName(FlatFilePos{file, 0}))) LogInfo("Post-quantum witness storage: released blk%05u.dat", file);
        if (!files_with_bodies.contains(file)) Remove(PQPath(BODY_PREFIX, file));
    }
    std::map<uint256, PQBlockEntry> changed;
    for (auto& [hash, entry] : m_pq_blocks) {
        // A record has to lie inside its file.
        const auto fits{[&](const char* prefix, uint64_t pos, uint64_t size) {
            std::error_code ec;
            const auto file_size{fs::file_size(PQPath(prefix, entry.file), ec)};
            return !ec && pos + size <= file_size;
        }};
        bool readable;
        if (State(entry) == PQBlockState::COPIED) {
            readable = fits(FULL_PREFIX, entry.kept_pos, entry.kept_size);
        } else {
            readable = fits(KEPT_PREFIX, entry.kept_pos, entry.kept_size);
            if (State(entry) == PQBlockState::SPLIT) readable = readable && fits(BODY_PREFIX, entry.body_pos, entry.body_size);
        }
        if (readable && entry.corrupt) {
            // An earlier run found this block unreadable. Look again: a file may have been
            // put back, and the hash in the entry says whether the bytes are the block's.
            std::string fault;
            if (State(entry) == PQBlockState::PRUNED) {
                std::vector<uint8_t> kept(entry.kept_size);
                const auto info{ReadPQFile(PQPath(KEPT_PREFIX, entry.file), entry.kept_pos, kept) == PQRead::OK ? PQParseKept(kept, fault) : std::nullopt};
                readable = info && info->block_hash == hash && info->block_sha256 == entry.block_sha256;
            } else {
                std::vector<uint8_t> block;
                readable = ReadPQEntry(block, hash, entry, fault);
            }
        }
        if (readable == !entry.corrupt) continue;
        if (readable) {
            LogInfo("Post-quantum witness storage: the stored records of block %s read correctly again", hash.ToString());
        } else {
            LogError("Post-quantum witness storage: the stored records of block %s are missing or damaged", hash.ToString());
        }
        entry.corrupt = !readable;
        changed.emplace(hash, entry);
    }
    for (const auto& [hash, entry] : m_pq_blocks) {
        if (entry.corrupt) m_pq_corrupt.insert(hash);
    }
    // On disk before anything is repaired: a repair changes the files this was read from.
    if (!changed.empty() && !m_block_tree_db->WritePQEntries(changed, {})) return false;
    if (fs::exists(dir)) {
        // Files that no committed manifest names: unfinished writes are dropped, anything else is set aside.
        std::vector<fs::path> stray;
        for (const auto& item : fs::directory_iterator(dir)) {
            if (!item.is_regular_file()) continue;
            const std::string name{fs::PathToString(item.path().filename())};
            if (name == "PRUNED") continue;
            const bool known{name.size() == 12 && name.ends_with(".dat") && files.contains(LocaleIndependentAtoi<int>(name.substr(3, 5)))};
            if (!known) stray.emplace_back(item.path());
        }
        for (const fs::path& path : stray) {
            if (fs::PathToString(path).ends_with(".tmp")) {
                Remove(path);
            } else {
                TryCreateDirectories(dir / "quarantine");
                LogWarning("Post-quantum witness storage: moving %s, which no manifest names, to quarantine", fs::PathToString(path.filename()));
                (void)RenameOver(path, dir / "quarantine" / path.filename());
            }
        }
        UpdatePQMarker();
    }
    return true;
}

bool BlockManager::SplitPQFile(int file, std::vector<CBlockIndex*> blocks)
{
    AssertLockHeld(::cs_main);
    std::map<unsigned int, const CBlockIndex*> by_position;
    for (const CBlockIndex* index : blocks) by_position.emplace(index->nDataPos, index);

    std::vector<uint8_t> kept_file, body_file, full_file;
    std::map<uint256, PQBlockEntry> entries;
    for (const auto& [position, index] : by_position) {
        const uint256 hash{index->GetBlockHash()};
        std::vector<uint8_t> raw;
        if (!ReadRawBlockFromFile(raw, FlatFilePos{file, index->nDataPos}, /*lowprio=*/true)) return false;

        PQBlockEntry entry;
        entry.generation = 1;
        entry.file = file;
        entry.data_pos = index->nDataPos;
        entry.original_size = raw.size();
        entry.block_sha256 = SingleSHA256(raw);

        // ST3: split only what a validation with script checks has recorded, and only when
        // the two records give back the original bytes. Everything else is copied whole.
        std::optional<PQSplitRecords> records;
        std::vector<PQField> fields;
        if (index->IsValid(BLOCK_VALID_SCRIPTS) && m_block_tree_db->ReadPQRecord(hash, fields) && !fields.empty()) {
            CBlock block;
            try {
                SpanReader{raw} >> TX_WITH_WITNESS(block);
            } catch (const std::exception&) {
                return false;
            }
            if (block.GetHash() != hash) return false;
            if (FieldsAreCandidates(block, fields)) records = PQSplitBlock(raw, block, fields);
            if (records) {
                std::string error;
                const auto joined{PQJoinBlock(records->kept, records->body, error)};
                if (!joined || *joined != raw) records.reset();
            }
        }
        if (records) {
            entry.state = static_cast<uint8_t>(PQBlockState::SPLIT);
            entry.kept_pos = kept_file.size();
            entry.kept_size = records->kept.size();
            entry.body_pos = body_file.size();
            entry.body_size = records->body.size();
            kept_file.insert(kept_file.end(), records->kept.begin(), records->kept.end());
            body_file.insert(body_file.end(), records->body.begin(), records->body.end());
        } else {
            entry.state = static_cast<uint8_t>(PQBlockState::COPIED);
            entry.kept_pos = full_file.size();
            entry.kept_size = raw.size();
            full_file.insert(full_file.end(), raw.begin(), raw.end());
        }
        entries.emplace(hash, entry);
    }

    // ST9: write beside the original, rename, publish the manifest, then release the original.
    const fs::path dir{m_opts.blocks_dir / "pqv1"};
    if (!TryCreateDirectories(dir) && !fs::exists(dir)) return false;
    const std::array<std::pair<fs::path, const std::vector<uint8_t>*>, 3> outputs{{
        {PQPath(KEPT_PREFIX, file), &kept_file}, {PQPath(BODY_PREFIX, file), &body_file}, {PQPath(FULL_PREFIX, file), &full_file}}};
    for (const auto& [path, data] : outputs) {
        if (!data->empty() && !WritePQFile(Tmp(path), *data)) return false;
    }
    PQCrashPoint(1, file);
    for (const auto& [path, data] : outputs) {
        if (!data->empty() && !RenameOver(Tmp(path), path)) return false;
    }
    DirectoryCommit(dir);
    PQCrashPoint(2, file);
    if (!m_block_tree_db->WritePQEntries(entries, {})) return false;
    PQCrashPoint(3, file);
    {
        LOCK(m_pq_mutex);
        for (const auto& [hash, entry] : entries) {
            m_pq_blocks[hash] = entry;
            m_pq_by_pos[{entry.file, entry.data_pos}] = hash;
        }
        // If a reader has it open and the system refuses, the next start removes it.
        Remove(m_block_file_seq.FileName(FlatFilePos{file, 0}));
    }
    DirectoryCommit(m_opts.blocks_dir);
    PQCrashPoint(4, file);
    LogInfo("Post-quantum witness storage: split blk%05u.dat, %u blocks", file, entries.size());
    return true;
}

bool BlockManager::PrunePQFile(int file, const CChain& active_chain, int limit)
{
    AssertLockHeld(::cs_main);
    std::map<uint256, PQBlockEntry> updates;
    {
        LOCK(m_pq_mutex);
        for (auto it{m_pq_by_pos.lower_bound({file, 0})}; it != m_pq_by_pos.end() && it->first.first == file; ++it) {
            const PQBlockEntry& entry{m_pq_blocks.at(it->second)};
            if (State(entry) == PQBlockState::SPLIT) updates.emplace(it->second, entry);
        }
    }
    if (updates.empty() || DoPruneLocksForbidPruning(m_blockfile_info.at(file))) return false;
    std::vector<CBlockIndex*> indexes;
    for (const auto& [hash, entry] : updates) {
        CBlockIndex* index{LookupBlockIndex(hash)};
        // ST8 again right before deleting. A block that was put back from a complete copy
        // stays; the body file is removed as a whole, so its file stays with it.
        if (!index || !active_chain.Contains(index) || index->nHeight > limit || entry.restored) return false;
        indexes.push_back(index);
    }

    // ST9: persist the new state and what the node can serve, then delete. The marker comes
    // first: one that is there without a PRUNED entry is corrected at the next start, a
    // PRUNED entry without it would let -reindex-chainstate through.
    for (auto& [hash, entry] : updates) {
        entry.state = static_cast<uint8_t>(PQBlockState::PRUNED);
        ++entry.generation;
    }
    if (FILE* marker{fsbridge::fopen(m_opts.blocks_dir / "pqv1" / "PRUNED", "a")}) {
        const bool committed{FileCommit(marker)};
        if (std::fclose(marker) != 0 || !committed) return false;
    } else {
        return false;
    }
    DirectoryCommit(m_opts.blocks_dir / "pqv1");
    PQCrashPoint(11, file);
    if (!m_block_tree_db->WritePQEntries(updates, {})) return false;
    // Block data is missing from here on, which the manifest tells the next start as well.
    m_have_pruned = true;
    for (CBlockIndex* index : indexes) {
        index->nStatus &= ~BLOCK_HAVE_DATA;
        m_dirty_blockindex.insert(index);
    }
    if (!WriteBlockIndexDB()) return false;
    {
        LOCK(m_pq_mutex);
        for (const auto& [hash, entry] : updates) m_pq_blocks[hash] = entry;
    }
    PQCrashPoint(5, file);
    {
        LOCK(m_pq_mutex);
        Remove(PQPath(BODY_PREFIX, file));
    }
    DirectoryCommit(m_opts.blocks_dir / "pqv1");
    PQCrashPoint(6, file);
    LogInfo("Post-quantum witness storage: deleted the bodies of %u blocks of blk%05u.dat", updates.size(), file);
    return true;
}

PQStoragePass BlockManager::ProcessPQStorage(const CChain& active_chain)
{
    AssertLockHeld(::cs_main);
    PQStoragePass pass;
    const int limit{active_chain.Height() - m_opts.pq_storage_keep};
    // Not while a snapshot is being validated in the background, and not while blocks are being disconnected.
    if (m_opts.pq_storage_mode == kernel::PQStorageMode::OFF || limit < 0 || m_snapshot_height || m_pq_pass_blocked > 0) return pass;

    std::set<int> open_files;
    int max_file;
    {
        LOCK(cs_LastBlockFile);
        for (const auto& cursor : m_blockfile_cursors) {
            if (cursor) open_files.insert(cursor->file_num);
        }
        max_file = MaxBlockfileNum();
    }
    std::map<int, std::vector<CBlockIndex*>> by_file;
    for (auto& [hash, index] : m_block_index) {
        if (index.nStatus & BLOCK_HAVE_DATA) by_file[index.nFile].push_back(&index);
    }

    for (int file{0}; file <= max_file; ++file) {
        if (open_files.contains(file) || IsPQConvertedFile(file)) continue;
        const CBlockFileInfo& info{m_blockfile_info.at(file)};
        const std::vector<CBlockIndex*>& blocks{by_file[file]};
        // ST8: a sealed file of the active chain in which every block is buried deep enough.
        if (blocks.empty() || blocks.size() != info.nBlocks || DoPruneLocksForbidPruning(info)) continue;
        if (!std::ranges::all_of(blocks, [&](const CBlockIndex* index) { return active_chain.Contains(index) && index->nHeight <= limit; })) continue;
        if (SplitPQFile(file, blocks)) pass.split_files.push_back(file);
    }

    if (m_opts.pq_storage_mode == kernel::PQStorageMode::PRUNE) {
        std::set<int> files;
        {
            LOCK(m_pq_mutex);
            for (const auto& [pos, hash] : m_pq_by_pos) files.insert(pos.first);
        }
        for (const int file : files) {
            if (PrunePQFile(file, active_chain, limit)) pass.pruned_files.push_back(file);
        }
    }
    return pass;
}

bool BlockManager::RestorePQBlock(const CBlock& block, CBlockIndex& index, std::string& error)
{
    AssertLockHeld(::cs_main);
    const uint256 hash{index.GetBlockHash()};
    const auto entry{GetPQEntry(hash)};
    if (!entry || (State(*entry) != PQBlockState::PRUNED && !IsPQCorrupt(index))) {
        error = "block is complete";
        return false;
    }
    std::vector<uint8_t> raw;
    VectorWriter{raw, 0} << TX_WITH_WITNESS(block);
    // What reads have found unreadable goes to disk first: the files those findings rest on are about to change.
    if (!SavePQCorruptMarks()) {
        error = "cannot write the manifest";
        return false;
    }

    // RESTORING: append to the files; the manifest keeps its entry until the bytes are on disk.
    PQBlockEntry updated{*entry};
    ++updated.generation;
    updated.restored = 1;
    updated.corrupt = 0;
    updated.original_size = raw.size();
    updated.block_sha256 = SingleSHA256(raw);
    const auto failed{[&](const char* why) { error = why; return false; }};
    bool stored{false};
    if (State(*entry) != PQBlockState::COPIED) {
        // The kept record is still good if the block gives back the bodies it names.
        std::vector<uint8_t> kept(entry->kept_size);
        std::string unused;
        if (ReadPQFile(PQPath(KEPT_PREFIX, entry->file), entry->kept_pos, kept) == PQRead::OK) {
            if (const auto body{PQBodyFromBlock(kept, raw, unused)}) {
                const auto pos{AppendPQFile(PQPath(BODY_PREFIX, entry->file), *body)};
                if (!pos) return failed("cannot write the body file");
                updated.state = static_cast<uint8_t>(PQBlockState::SPLIT);
                updated.body_pos = *pos;
                updated.body_size = body->size();
                stored = true;
            }
        }
    }
    if (!stored) {
        // No usable kept record: make both records again from the validation record, or keep the block whole.
        std::optional<PQSplitRecords> records;
        std::vector<PQField> fields;
        if (m_block_tree_db->ReadPQRecord(hash, fields) && !fields.empty() && FieldsAreCandidates(block, fields)) {
            records = PQSplitBlock(raw, block, fields);
            std::string unused;
            if (records && PQJoinBlock(records->kept, records->body, unused) != raw) records.reset();
        }
        if (records) {
            const auto kept_pos{AppendPQFile(PQPath(KEPT_PREFIX, entry->file), records->kept)};
            const auto body_pos{AppendPQFile(PQPath(BODY_PREFIX, entry->file), records->body)};
            if (!kept_pos || !body_pos) return failed("cannot write the record files");
            updated.state = static_cast<uint8_t>(PQBlockState::SPLIT);
            updated.kept_pos = *kept_pos;
            updated.kept_size = records->kept.size();
            updated.body_pos = *body_pos;
            updated.body_size = records->body.size();
        } else {
            const auto pos{AppendPQFile(PQPath(FULL_PREFIX, entry->file), raw)};
            if (!pos) return failed("cannot write the complete copy");
            updated.state = static_cast<uint8_t>(PQBlockState::COPIED);
            updated.kept_pos = *pos;
            updated.kept_size = raw.size();
            updated.body_pos = updated.body_size = 0;
        }
    }
    DirectoryCommit(m_opts.blocks_dir / "pqv1");
    PQCrashPoint(9, entry->file);

    if (!m_block_tree_db->WritePQEntries({{hash, updated}}, {})) return failed("cannot write the manifest");
    {
        LOCK(m_pq_mutex);
        m_pq_blocks[hash] = updated;
        m_pq_corrupt.erase(hash);
        m_pq_corrupt_unsaved.erase(hash);
        UpdatePQMarker();
    }
    index.nStatus |= BLOCK_HAVE_DATA;
    index.nFile = updated.file;
    index.nDataPos = updated.data_pos;
    m_dirty_blockindex.insert(&index);
    m_pq_refill.erase(&index);
    LogInfo("Post-quantum witness storage: restored block %s at height %d", hash.ToString(), index.nHeight);
    return true;
}

std::vector<int> BlockManager::ExportPQStorage(std::vector<int>& incomplete)
{
    AssertLockHeld(::cs_main);
    std::map<int, std::vector<std::pair<uint256, PQBlockEntry>>> by_file;
    {
        LOCK(m_pq_mutex);
        for (const auto& [pos, hash] : m_pq_by_pos) by_file[pos.first].emplace_back(hash, m_pq_blocks.at(hash));
    }
    std::vector<int> exported;
    for (const auto& [file, blocks] : by_file) {
        if (std::ranges::any_of(blocks, [](const auto& item) { return State(item.second) == PQBlockState::PRUNED; })) {
            incomplete.push_back(file);
            continue;
        }
        // Rebuild the original file: every block at its original position, with the usual header.
        const fs::path original{m_block_file_seq.FileName(FlatFilePos{file, 0})};
        bool ok{true};
        {
            AutoFile out{fsbridge::fopen(Tmp(original), "wb"), m_xor_key};
            ok = !out.IsNull();
            try {
                uint64_t written{0};
                for (const auto& [hash, entry] : blocks) { // ascending by position
                    std::vector<uint8_t> raw;
                    if (!ok || !WITH_LOCK(m_pq_mutex, return ReadPQStoredLocked(raw, hash, entry)) || entry.data_pos < written + BLOCK_SERIALIZATION_HEADER_SIZE) {
                        ok = false;
                        break;
                    }
                    const std::vector<uint8_t> padding(entry.data_pos - BLOCK_SERIALIZATION_HEADER_SIZE - written);
                    out.write(MakeByteSpan(padding));
                    out << GetParams().MessageStart() << static_cast<uint32_t>(raw.size());
                    out.write(MakeByteSpan(raw));
                    written = uint64_t{entry.data_pos} + raw.size();
                }
            } catch (const std::exception&) {
                ok = false;
            }
            if (!out.IsNull()) {
                const bool committed{out.Commit()};
                ok = out.fclose() == 0 && committed && ok;
            }
        }
        if (!ok || !RenameOver(Tmp(original), original)) {
            Remove(Tmp(original));
            incomplete.push_back(file);
            continue;
        }
        DirectoryCommit(m_opts.blocks_dir);
        PQCrashPoint(7, file);
        std::vector<uint256> erase;
        for (const auto& [hash, entry] : blocks) erase.push_back(hash);
        // Without its entry a block is what the block index on disk says it is, so that comes first:
        // a restored block may still be recorded there as having no data.
        if (!WriteBlockIndexDB() || !m_block_tree_db->WritePQEntries({}, erase)) {
            incomplete.push_back(file);
            continue;
        }
        PQCrashPoint(8, file);
        {
            LOCK(m_pq_mutex);
            for (const auto& [hash, entry] : blocks) {
                m_pq_blocks.erase(hash);
                m_pq_by_pos.erase({entry.file, entry.data_pos});
                m_pq_corrupt.erase(hash);
                m_pq_corrupt_unsaved.erase(hash);
            }
            for (const char* prefix : {KEPT_PREFIX, BODY_PREFIX, FULL_PREFIX}) Remove(PQPath(prefix, file));
        }
        exported.push_back(file);
    }
    return exported;
}

PQStorageInfo BlockManager::GetPQStorageInfo(const CChain& active_chain) const
{
    AssertLockHeld(::cs_main);
    PQStorageInfo info;
    info.mode = m_opts.pq_storage_mode;
    info.keep = m_opts.pq_storage_keep;
    {
        LOCK(m_pq_mutex);
        for (const auto& [hash, entry] : m_pq_blocks) {
            switch (State(entry)) {
            case PQBlockState::SPLIT:
                ++info.split_blocks;
                info.split_bytes += uint64_t{entry.kept_size} + entry.body_size;
                break;
            case PQBlockState::PRUNED:
                ++info.pruned_blocks;
                info.split_bytes += entry.kept_size;
                info.released_bytes += entry.body_size;
                break;
            case PQBlockState::COPIED:
                ++info.copied_blocks;
                break;
            }
        }
        info.corrupt.assign(m_pq_corrupt.begin(), m_pq_corrupt.end());
    }
    const CBlockIndex* index{active_chain.Tip()};
    while (index && index->pprev && (index->pprev->nStatus & BLOCK_HAVE_DATA)) index = index->pprev;
    info.earliest_complete_height = index ? index->nHeight : 0;
    for (const CBlockIndex* needed : m_pq_refill) info.refill.emplace_back(needed->nHeight, needed->GetBlockHash());
    std::ranges::sort(info.refill);
    return info;
}

} // namespace node
