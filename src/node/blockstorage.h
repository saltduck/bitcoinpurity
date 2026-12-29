// Copyright (c) 2011-2022 The Bitcoin Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_NODE_BLOCKSTORAGE_H
#define BITCOIN_NODE_BLOCKSTORAGE_H

#include <attributes.h>
#include <chain.h>
#include <dbwrapper.h>
#include <flatfile.h>
#include <kernel/blockmanager_opts.h>
#include <kernel/chainparams.h>
#include <kernel/cs_main.h>
#include <kernel/messagestartchars.h>
#include <node/pqstorage.h>
#include <primitives/block.h>
#include <streams.h>
#include <sync.h>
#include <uint256.h>
#include <util/fs.h>
#include <util/hasher.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

class BlockValidationState;
class CBlockUndo;
class Chainstate;
class ChainstateManager;
namespace Consensus {
struct Params;
}
namespace node {
struct PruneLockInfo;
};
namespace util {
class SignalInterrupt;
} // namespace util

namespace node {
struct PQBlockEntry;
} // namespace node

namespace kernel {
/** Access to the block database (blocks/index/) */
class BlockTreeDB : public CDBWrapper
{
public:
    using CDBWrapper::CDBWrapper;
    bool ReadSignetConsensus(std::string& value, uint256& activation);
    bool WriteSignetConsensus(const std::string& value, const uint256& activation);
    bool WriteBatchSync(const std::vector<std::pair<int, const CBlockFileInfo*>>& fileInfo, int nLastFile, const std::vector<const CBlockIndex*>& blockinfo, const std::unordered_map<std::string, node::PruneLockInfo>& prune_locks);
    bool ReadBlockFileInfo(int nFile, CBlockFileInfo& info);
    bool ReadLastBlockFile(int& nFile);
    bool WriteReindexing(bool fReindexing);
    void ReadReindexing(bool& fReindexing);
    bool WritePruneLock(const std::string& name, const node::PruneLockInfo&);
    bool DeletePruneLock(const std::string& name);
    bool WriteFlag(const std::string& name, bool fValue);
    bool ReadFlag(const std::string& name, bool& fValue);
    bool LoadBlockIndexGuts(const Consensus::Params& consensusParams, std::function<CBlockIndex*(const uint256&)> insertBlockIndex, const util::SignalInterrupt& interrupt)
        EXCLUSIVE_LOCKS_REQUIRED(::cs_main);
    bool LoadPruneLocks(std::unordered_map<std::string, node::PruneLockInfo>& prune_locks, const util::SignalInterrupt& interrupt);
    // Post-quantum witness storage: validation records and the manifest of converted blocks.
    bool WritePQRecords(const std::map<uint256, std::vector<node::PQField>>& records);
    bool ReadPQRecord(const uint256& block_hash, std::vector<node::PQField>& fields);
    bool WritePQEntries(const std::map<uint256, node::PQBlockEntry>& entries, const std::vector<uint256>& erase);
    bool LoadPQEntries(std::map<uint256, node::PQBlockEntry>& entries);
};
} // namespace kernel

namespace node {
/** Where a block converted by the post-quantum witness storage mode is
 *  (doc/purity-pqc-witness-storage.md, ST10). A block without an entry is in
 *  its original block file. */
enum class PQBlockState : uint8_t {
    SPLIT = 1,  //!< Kept record and body record present; the block can be reassembled.
    PRUNED = 2, //!< Kept record only.
    COPIED = 3, //!< Complete block, copied out of its original file unchanged.
};

struct PQBlockEntry {
    //! Format of the entry. No valid state has this value, so an entry of an
    //! earlier, unversioned layout is recognized and refused.
    static constexpr uint8_t VERSION{0x10};

    uint8_t version{VERSION};
    uint8_t state{0};
    uint8_t restored{0};      //!< Put back from a complete copy; its bodies are not deleted again.
    uint8_t corrupt{0};       //!< The stored records failed a check or lack a file; cleared when the block is stored again.
    uint32_t generation{0};
    int32_t file{0};          //!< Number of the original block file; names the files in pqv1 as well.
    uint32_t data_pos{0};     //!< Position of the block in the original file.
    uint32_t original_size{0};
    uint32_t kept_pos{0};     //!< PQB1 record, or the complete block when COPIED.
    uint32_t kept_size{0};
    uint32_t body_pos{0};     //!< PQW1 record, meaningful when SPLIT.
    uint32_t body_size{0};
    uint256 block_sha256;     //!< Single SHA256 of the complete block, checked whenever it is read.

    SERIALIZE_METHODS(PQBlockEntry, obj)
    {
        READWRITE(obj.version, obj.state, obj.restored, obj.corrupt, obj.generation, obj.file, obj.data_pos, obj.original_size,
                  obj.kept_pos, obj.kept_size, obj.body_pos, obj.body_size, obj.block_sha256);
    }
};

//! Result of one pass of the storage mode.
struct PQStoragePass {
    std::vector<int> split_files;
    std::vector<int> pruned_files;
};

//! Figures for monitoring (ST15).
struct PQStorageInfo {
    kernel::PQStorageMode mode{kernel::PQStorageMode::OFF};
    int keep{0};
    int split_blocks{0}, pruned_blocks{0}, copied_blocks{0};
    uint64_t split_bytes{0};    //!< Size of the kept and body records present.
    uint64_t released_bytes{0}; //!< Size of the body records deleted.
    int earliest_complete_height{0}; //!< Lowest height from which every block up to the tip is complete.
    std::vector<uint256> corrupt;
    std::vector<std::pair<int, uint256>> refill; //!< Height and hash of blocks whose bodies a chain switch needs.
};
} // namespace node

namespace node {
using kernel::BlockTreeDB;

/** The pre-allocation chunk size for blk?????.dat files (since 0.8) */
static const uint64_t BLOCKFILE_CHUNK_SIZE = 0x1000000; // 16 MiB
/** The pre-allocation chunk size for rev?????.dat files (since 0.8) */
static const uint64_t UNDOFILE_CHUNK_SIZE = 0x100000; // 1 MiB
/** The maximum size of a blk?????.dat file (since 0.8) */
static const uint64_t MAX_BLOCKFILE_SIZE = 0x8000000; // 128 MiB

/** Size of header written by WriteBlock before a serialized CBlock (8 bytes) */
static constexpr uint64_t BLOCK_SERIALIZATION_HEADER_SIZE{std::tuple_size_v<MessageStartChars> + sizeof(uint32_t)};

/** Total overhead when writing undo data: header (8 bytes) plus checksum (32 bytes) */
static constexpr uint64_t UNDO_DATA_DISK_OVERHEAD{BLOCK_SERIALIZATION_HEADER_SIZE + uint256::size()};

// Because validation code takes pointers to the map's CBlockIndex objects, if
// we ever switch to another associative container, we need to either use a
// container that has stable addressing (true of all std associative
// containers), or make the key a `std::unique_ptr<CBlockIndex>`
using BlockMap = std::unordered_map<uint256, CBlockIndex, BlockHasher>;

struct CBlockIndexWorkComparator {
    bool operator()(const CBlockIndex* pa, const CBlockIndex* pb) const;
};

struct CBlockIndexHeightOnlyComparator {
    /* Only compares the height of two block indices, doesn't try to tie-break */
    bool operator()(const CBlockIndex* pa, const CBlockIndex* pb) const;
};

struct PruneLockInfo {
    std::string desc; //! Arbitrary human-readable description of the lock purpose
    uint64_t height_first{std::numeric_limits<uint64_t>::max()}; //! Height of earliest block that should be kept and not pruned
    uint64_t height_last{std::numeric_limits<uint64_t>::max()}; //! Height of latest block that should be kept and not pruned
    bool temporary{true};

    SERIALIZE_METHODS(PruneLockInfo, obj)
    {
        READWRITE(obj.desc);
        READWRITE(VARINT(obj.height_first));
        READWRITE(VARINT(obj.height_last));
    }
};

enum BlockfileType {
    // Values used as array indexes - do not change carelessly.
    NORMAL = 0,
    ASSUMED = 1,
    NUM_TYPES = 2,
};

std::ostream& operator<<(std::ostream& os, const BlockfileType& type);

struct BlockfileCursor {
    // The latest blockfile number.
    int file_num{0};

    // Track the height of the highest block in file_num whose undo
    // data has been written. Block data is written to block files in download
    // order, but is written to undo files in validation order, which is
    // usually in order by height. To avoid wasting disk space, undo files will
    // be trimmed whenever the corresponding block file is finalized and
    // the height of the highest block written to the block file equals the
    // height of the highest block written to the undo file. This is a
    // heuristic and can sometimes preemptively trim undo files that will write
    // more data later, and sometimes fail to trim undo files that can't have
    // more data written later.
    int undo_height{0};
};

std::ostream& operator<<(std::ostream& os, const BlockfileCursor& cursor);


/**
 * Maintains a tree of blocks (stored in `m_block_index`) which is consulted
 * to determine where the most-work tip is.
 *
 * This data is used mostly in `Chainstate` - information about, e.g.,
 * candidate tips is not maintained here.
 */
class BlockManager
{
    friend Chainstate;
    friend ChainstateManager;

private:
    const CChainParams& GetParams() const { return m_opts.chainparams; }
    const Consensus::Params& GetConsensus() const { return m_opts.chainparams.GetConsensus(); }
    /**
     * Load the blocktree off disk and into memory. Populate certain metadata
     * per index entry (nStatus, nChainWork, nTimeMax, etc.) as well as peripheral
     * collections like m_dirty_blockindex.
     */
    bool LoadBlockIndex(const std::optional<uint256>& snapshot_blockhash)
        EXCLUSIVE_LOCKS_REQUIRED(cs_main);

    /** Return false if block file or undo file flushing fails. */
    [[nodiscard]] bool FlushBlockFile(int blockfile_num, bool fFinalize, bool finalize_undo);

    /** Return false if undo file flushing fails. */
    [[nodiscard]] bool FlushUndoFile(int block_file, bool finalize = false);

    /**
     * Helper function performing various preparations before a block can be saved to disk:
     * Returns the correct position for the block to be saved, which may be in the current or a new
     * block file depending on nAddSize. May flush the previous blockfile to disk if full, updates
     * blockfile info, and checks if there is enough disk space to save the block.
     *
     * The nAddSize argument passed to this function should include not just the size of the serialized CBlock, but also the size of
     * separator fields (BLOCK_SERIALIZATION_HEADER_SIZE).
     */
    [[nodiscard]] FlatFilePos FindNextBlockPos(uint64_t nAddSize, unsigned int nHeight, uint64_t nTime);
    [[nodiscard]] bool FlushChainstateBlockFile(int tip_height);
    bool FindUndoPos(BlockValidationState& state, int nFile, FlatFilePos& pos, uint64_t nAddSize);

    AutoFile OpenUndoFile(const FlatFilePos& pos, bool fReadOnly = false) const;

    bool DoPruneLocksForbidPruning(const CBlockFileInfo& block_file_info) EXCLUSIVE_LOCKS_REQUIRED(::cs_main);

    /* Calculate the block/rev files to delete based on height specified by user with RPC command pruneblockchain */
    void FindFilesToPruneManual(
        std::set<int>& setFilesToPrune,
        int nManualPruneHeight,
        const Chainstate& chain,
        ChainstateManager& chainman);

    /**
     * Prune block and undo files (blk???.dat and rev???.dat) so that the disk space used is less than a user-defined target.
     * The user sets the target (in MB) on the command line or in config file.  This will be run on startup and whenever new
     * space is allocated in a block or undo file, staying below the target. Changing back to unpruned requires a reindex
     * (which in this case means the blockchain must be re-downloaded.)
     *
     * Pruning functions are called from FlushStateToDisk when the m_check_for_pruning flag has been set.
     * Block and undo files are deleted in lock-step (when blk00003.dat is deleted, so is rev00003.dat.)
     * Pruning cannot take place until the longest chain is at least a certain length (CChainParams::nPruneAfterHeight).
     * Pruning will never delete a block within a defined distance (currently 288) from the active chain's tip.
     * The block index is updated by unsetting HAVE_DATA and HAVE_UNDO for any blocks that were stored in the deleted files.
     * A db flag records the fact that at least some block files have been pruned.
     *
     * @param[out]   setFilesToPrune   The set of file indices that can be unlinked will be returned
     * @param        last_prune        The last height we're able to prune, according to the prune locks
     */
    void FindFilesToPrune(
        std::set<int>& setFilesToPrune,
        int last_prune,
        const Chainstate& chain,
        ChainstateManager& chainman);

    RecursiveMutex cs_LastBlockFile;
    std::vector<CBlockFileInfo> m_blockfile_info;

    //! Since assumedvalid chainstates may be syncing a range of the chain that is very
    //! far away from the normal/background validation process, we should segment blockfiles
    //! for assumed chainstates. Otherwise, we might have wildly different height ranges
    //! mixed into the same block files, which would impair our ability to prune
    //! effectively.
    //!
    //! This data structure maintains separate blockfile number cursors for each
    //! BlockfileType. The ASSUMED state is initialized, when necessary, in FindNextBlockPos().
    //!
    //! The first element is the NORMAL cursor, second is ASSUMED.
    std::array<std::optional<BlockfileCursor>, BlockfileType::NUM_TYPES>
        m_blockfile_cursors GUARDED_BY(cs_LastBlockFile) = {
            BlockfileCursor{},
            std::nullopt,
    };
    int MaxBlockfileNum() const EXCLUSIVE_LOCKS_REQUIRED(cs_LastBlockFile)
    {
        static const BlockfileCursor empty_cursor;
        const auto& normal = m_blockfile_cursors[BlockfileType::NORMAL].value_or(empty_cursor);
        const auto& assumed = m_blockfile_cursors[BlockfileType::ASSUMED].value_or(empty_cursor);
        return std::max(normal.file_num, assumed.file_num);
    }

    /** Global flag to indicate we should check to see if there are
     *  block/undo files that should be deleted.  Set on startup
     *  or if we allocate more file space when we're in prune mode
     */
    bool m_check_for_pruning = false;

    const bool m_prune_mode;

    const Obfuscation m_xor_key;

    /** Dirty block index entries. */
    std::set<CBlockIndex*> m_dirty_blockindex;

    /** Dirty block file entries. */
    std::set<int> m_dirty_fileinfo;

public:
    /**
     * Map from external index name to oldest block that must not be pruned.
     *
     * @note Internally, only blocks before height (height_first - PRUNE_LOCK_BUFFER - 1) and
     * after height (height_last + PRUNE_LOCK_BUFFER) will be pruned, but callers should
     * avoid assuming any particular buffer size.
     */
    std::unordered_map<std::string, PruneLockInfo> m_prune_locks GUARDED_BY(::cs_main);

private:
    BlockfileType BlockfileTypeForHeight(int height);

    const kernel::BlockManagerOpts m_opts;

    const FlatFileSeq m_block_file_seq;
    const FlatFileSeq m_undo_file_seq;

public:
    using Options = kernel::BlockManagerOpts;

    explicit BlockManager(const util::SignalInterrupt& interrupt, Options opts);

    const util::SignalInterrupt& m_interrupt;
    std::atomic<bool> m_importing{false};

    /**
     * Whether all blockfiles have been added to the block tree database.
     * Normally true, but set to false when a reindex is requested and the
     * database is wiped. The value is persisted in the database across restarts
     * and will be false until reindexing completes.
     */
    std::atomic_bool m_blockfiles_indexed{true};

    BlockMap m_block_index GUARDED_BY(cs_main);

    /**
     * The height of the base block of an assumeutxo snapshot, if one is in use.
     *
     * This controls how blockfiles are segmented by chainstate type to avoid
     * comingling different height regions of the chain when an assumedvalid chainstate
     * is in use. If heights are drastically different in the same blockfile, pruning
     * suffers.
     *
     * This is set during ActivateSnapshot() or upon LoadBlockIndex() if a snapshot
     * had been previously loaded. After the snapshot is validated, this is unset to
     * restore normal LoadBlockIndex behavior.
     */
    std::optional<int> m_snapshot_height;

    std::vector<CBlockIndex*> GetAllBlockIndices() EXCLUSIVE_LOCKS_REQUIRED(::cs_main);

    /**
     * All pairs A->B, where A (or one of its ancestors) misses transactions, but B has transactions.
     */
    std::multimap<CBlockIndex*, CBlockIndex*> m_blocks_unlinked;
    void AddUnlinkedBlock(CBlockIndex* block) EXCLUSIVE_LOCKS_REQUIRED(cs_main);

    std::unique_ptr<BlockTreeDB> m_block_tree_db GUARDED_BY(::cs_main);

private:
    //! Guards the manifest and the files in pqv1. Taken after cs_main; a reader needs only this.
    mutable RecursiveMutex m_pq_mutex;
    std::map<uint256, PQBlockEntry> m_pq_blocks GUARDED_BY(m_pq_mutex);
    std::map<std::pair<int, unsigned int>, uint256> m_pq_by_pos GUARDED_BY(m_pq_mutex);
    mutable std::set<uint256> m_pq_corrupt GUARDED_BY(m_pq_mutex);
    //! Blocks found corrupt by a read, not yet marked so in the manifest on disk.
    mutable std::set<uint256> m_pq_corrupt_unsaved GUARDED_BY(m_pq_mutex);
    std::map<uint256, std::vector<PQField>> m_pq_pending_records GUARDED_BY(::cs_main);
    std::set<const CBlockIndex*> m_pq_refill GUARDED_BY(::cs_main);
    std::atomic<int> m_pq_pass_blocked{0};

    enum class PQRead { OK, CANNOT_OPEN, SHORT };
    fs::path PQPath(const char* prefix, int file) const;
    void PQCrashPoint(int point, int file) const;
    //! Write the corrupt marks that reads have found since the last call.
    bool SavePQCorruptMarks() EXCLUSIVE_LOCKS_REQUIRED(::cs_main);
    PQRead ReadPQFile(const fs::path& path, uint32_t pos, std::span<uint8_t> out) const;
    bool WritePQFile(const fs::path& path, std::span<const uint8_t> data) const;
    //! Append to a file in pqv1, creating it if needed. Returns the position of the data.
    std::optional<uint32_t> AppendPQFile(const fs::path& path, std::span<const uint8_t> data) const;
    //! Size of the files that stand in for converted block files.
    uint64_t PQFilesSize() const;
    bool LoadPQStorage() EXCLUSIVE_LOCKS_REQUIRED(::cs_main);
    bool SplitPQFile(int file, std::vector<CBlockIndex*> blocks) EXCLUSIVE_LOCKS_REQUIRED(::cs_main);
    bool PrunePQFile(int file, const CChain& active_chain, int limit) EXCLUSIVE_LOCKS_REQUIRED(::cs_main);
    void UpdatePQMarker() const EXCLUSIVE_LOCKS_REQUIRED(m_pq_mutex);
    //! Read a block that is not in its original file. Sets `handled` when the position belongs to a converted block.
    bool ReadPQStored(std::vector<uint8_t>& block, const FlatFilePos& pos, bool& handled) const;
    bool ReadPQStoredLocked(std::vector<uint8_t>& block, const uint256& hash, const PQBlockEntry& entry) const EXCLUSIVE_LOCKS_REQUIRED(m_pq_mutex);
    //! Read and check a stored block whatever marks it has. `fault` is set when the stored block itself is at fault.
    bool ReadPQEntry(std::vector<uint8_t>& block, const uint256& hash, const PQBlockEntry& entry, std::string& fault) const;
    bool ReadRawBlockFromFile(std::vector<uint8_t>& block, const FlatFilePos& pos, bool lowprio) const;

public:
    bool WriteBlockIndexDB() EXCLUSIVE_LOCKS_REQUIRED(::cs_main);
    bool LoadBlockIndexDB(const std::optional<uint256>& snapshot_blockhash)
        EXCLUSIVE_LOCKS_REQUIRED(::cs_main);

    /**
     * Remove any pruned block & undo files that are still on disk.
     * This could happen on some systems if the file was still being read while unlinked,
     * or if we crash before unlinking.
     */
    void ScanAndUnlinkAlreadyPrunedFiles() EXCLUSIVE_LOCKS_REQUIRED(::cs_main);

    CBlockIndex* AddToBlockIndex(const CBlockHeader& block, CBlockIndex*& best_header) EXCLUSIVE_LOCKS_REQUIRED(cs_main);
    /** Create a new block index entry for a given block hash */
    CBlockIndex* InsertBlockIndex(const uint256& hash) EXCLUSIVE_LOCKS_REQUIRED(cs_main);

    //! Mark one block file as pruned (modify associated database entries)
    void PruneOneBlockFile(const int fileNumber) EXCLUSIVE_LOCKS_REQUIRED(cs_main);

    CBlockIndex* LookupBlockIndex(const uint256& hash) EXCLUSIVE_LOCKS_REQUIRED(cs_main);
    const CBlockIndex* LookupBlockIndex(const uint256& hash) const EXCLUSIVE_LOCKS_REQUIRED(cs_main);

    /** Get block file info entry for one block file */
    CBlockFileInfo* GetBlockFileInfo(size_t n);

    bool WriteBlockUndo(const CBlockUndo& blockundo, BlockValidationState& state, CBlockIndex& block)
        EXCLUSIVE_LOCKS_REQUIRED(::cs_main);

    /** Store block on disk and update block file statistics.
     *
     * @param[in]  block        the block to be stored
     * @param[in]  nHeight      the height of the block
     *
     * @returns in case of success, the position to which the block was written to
     *          in case of an error, an empty FlatFilePos
     */
    FlatFilePos WriteBlock(const CBlock& block, int nHeight);

    /** Update blockfile info while processing a block during reindex. The block must be available on disk.
     *
     * @param[in]  block        the block being processed
     * @param[in]  nHeight      the height of the block
     * @param[in]  pos          the position of the serialized CBlock on disk
     */
    void UpdateBlockInfo(const CBlock& block, unsigned int nHeight, const FlatFilePos& pos);

    /** Whether running in -prune mode. */
    [[nodiscard]] bool IsPruneMode() const { return m_prune_mode; }

    /** Attempt to stay below this number of bytes of block files. */
    [[nodiscard]] uint64_t GetPruneTarget() const { return m_opts.prune_target; }
    [[nodiscard]] uint64_t GetPruneTargetForChainstate(const Chainstate& chain, ChainstateManager& chainman) const EXCLUSIVE_LOCKS_REQUIRED(cs_main);
    static constexpr auto PRUNE_TARGET_MANUAL{std::numeric_limits<uint64_t>::max()};

    [[nodiscard]] bool LoadingBlocks() const { return m_importing || !m_blockfiles_indexed; }

    /** Calculate the amount of disk space the block & undo files currently use */
    uint64_t CalculateCurrentUsage();

    //! Returns last CBlockIndex* that is a checkpoint
    const CBlockIndex* GetLastCheckpoint(const CCheckpointData& data) EXCLUSIVE_LOCKS_REQUIRED(cs_main);

    //! Check if all blocks in the [upper_block, lower_block] range have data available.
    //! The caller is responsible for ensuring that lower_block is an ancestor of upper_block
    //! (part of the same chain).
    bool CheckBlockDataAvailability(const CBlockIndex& upper_block LIFETIMEBOUND, const CBlockIndex& lower_block LIFETIMEBOUND) EXCLUSIVE_LOCKS_REQUIRED(::cs_main);

    /**
     * @brief Returns the earliest block with specified `status_mask` flags set after
     * the latest block _not_ having those flags.
     *
     * This function starts from `upper_block`, which must have all
     * `status_mask` flags set, and iterates backwards through its ancestors. It
     * continues as long as each block has all `status_mask` flags set, until
     * reaching the oldest ancestor or `lower_block`.
     *
     * @pre `upper_block` must have all `status_mask` flags set.
     * @pre `lower_block` must be null or an ancestor of `upper_block`
     *
     * @param upper_block The starting block for the search, which must have all
     *                    `status_mask` flags set.
     * @param status_mask Bitmask specifying required status flags.
     * @param lower_block The earliest possible block to return. If null, the
     *                    search can extend to the genesis block.
     *
     * @return A non-null pointer to the earliest block between `upper_block`
     *         and `lower_block`, inclusive, such that every block between the
     *         returned block and `upper_block` has `status_mask` flags set.
     */
    const CBlockIndex* GetFirstBlock(
        const CBlockIndex& upper_block LIFETIMEBOUND,
        uint32_t status_mask,
        const CBlockIndex* lower_block = nullptr
    ) const EXCLUSIVE_LOCKS_REQUIRED(::cs_main);

    /** True if block data may be missing: block files have been pruned, or
     *  post-quantum witness storage has deleted bodies. */
    bool m_have_pruned = false;
    /** True if -prune has ever removed block files, as the block index database records. */
    bool m_have_pruned_files = false;

    // Post-quantum witness storage (doc/purity-pqc-witness-storage.md).

    [[nodiscard]] kernel::PQStorageMode GetPQStorageMode() const { return m_opts.pq_storage_mode; }
    //! Remember which witness elements of a block validation has verified (ST3), to be written with the block index.
    void AddPQRecord(const uint256& block_hash, std::vector<PQField> fields) EXCLUSIVE_LOCKS_REQUIRED(::cs_main);
    //! Split sealed block files that are buried deep enough and, in prune mode, delete their bodies (ST8, ST9).
    PQStoragePass ProcessPQStorage(const CChain& active_chain) EXCLUSIVE_LOCKS_REQUIRED(::cs_main);
    //! Whether the bodies of the block were deleted.
    bool IsPQPruned(const CBlockIndex& index) const;
    //! Whether the stored records of the block failed a check or lack a file.
    bool IsPQCorrupt(const CBlockIndex& index) const;
    enum class PQReadable {
        YES,   //!< Not converted, or converted and read correctly just now.
        NO,    //!< Its bodies were deleted, or its records are damaged.
        RETRY, //!< This read failed without a fault of the stored block.
    };
    /** Whether a block can be read. Reads a converted block to find out, so this is
     *  for the places that are about to depend on it: disconnecting or connecting it. */
    PQReadable CheckPQReadable(const CBlockIndex& index) const EXCLUSIVE_LOCKS_REQUIRED(::cs_main);
    //! Whether any block is kept outside its original file.
    bool HasPQBlocks() const;
    bool HasPQCorrupt() const;
    //! Whether any block has deleted bodies.
    bool HasPQPruned() const;

    /** While one exists, no pass runs: blocks are being disconnected, and a pass
     *  must not delete bodies that the operation still has to read. */
    class PQPassBlocker
    {
        BlockManager& m_blockman;

    public:
        explicit PQPassBlocker(BlockManager& blockman) : m_blockman{blockman} { ++m_blockman.m_pq_pass_blocked; }
        ~PQPassBlocker() { --m_blockman.m_pq_pass_blocked; }
        PQPassBlocker(const PQPassBlocker&) = delete;
        PQPassBlocker& operator=(const PQPassBlocker&) = delete;
    };
    //! Whether any block has deleted bodies, or the mode may delete them.
    bool PQStorageLimitsHistory() const;
    std::optional<PQBlockEntry> GetPQEntry(const uint256& block_hash) const;
    //! The PQB1 record of a split or pruned block.
    std::optional<std::vector<uint8_t>> ReadPQKept(const uint256& block_hash) const;
    /** Store again a block whose bodies were deleted or whose records are corrupt (ST12).
     *  The caller has checked that `block` is the block of `index`, witness
     *  commitment included. A false result is a local failure. */
    bool RestorePQBlock(const CBlock& block, CBlockIndex& index, std::string& error) EXCLUSIVE_LOCKS_REQUIRED(::cs_main);
    //! Rebuild the original block files of every converted file without deleted bodies (ST15).
    //! Returns the files rebuilt; `incomplete` receives those left because bodies are missing.
    std::vector<int> ExportPQStorage(std::vector<int>& incomplete) EXCLUSIVE_LOCKS_REQUIRED(::cs_main);
    PQStorageInfo GetPQStorageInfo(const CChain& active_chain) const EXCLUSIVE_LOCKS_REQUIRED(::cs_main);
    //! Record that a chain switch needs the bodies of this block.
    void AddPQRefill(const CBlockIndex& index) EXCLUSIVE_LOCKS_REQUIRED(::cs_main) { m_pq_refill.insert(&index); }
    void RemovePQRefill(const CBlockIndex& index) EXCLUSIVE_LOCKS_REQUIRED(::cs_main) { m_pq_refill.erase(&index); }
    //! Whether a converted file replaces this original block file.
    bool IsPQConvertedFile(int file) const;
    //! Test only (-pqstoragecrashpoint=10): flush completely after the first block that invalidateblock disconnects.
    bool PQTestFlushWhileDisconnecting() const { return m_opts.pq_storage_crash_point == 10; }

    //! Check whether the block associated with this index entry is pruned or not.
    bool IsBlockPruned(const CBlockIndex& block) const EXCLUSIVE_LOCKS_REQUIRED(::cs_main);

    bool PruneLockExists(const std::string& name) const SHARED_LOCKS_REQUIRED(::cs_main);
    //! Create or update a prune lock identified by its name
    bool UpdatePruneLock(const std::string& name, const PruneLockInfo& lock_info, bool sync=false) EXCLUSIVE_LOCKS_REQUIRED(::cs_main);
    bool DeletePruneLock(const std::string& name) EXCLUSIVE_LOCKS_REQUIRED(::cs_main);

    /** Open a block file (blk?????.dat) */
    AutoFile OpenBlockFile(const FlatFilePos& pos, bool fReadOnly) const;

    /** Translation to a filesystem path */
    fs::path GetBlockPosFilename(const FlatFilePos& pos) const;

    /**
     *  Actually unlink the specified files
     */
    void UnlinkPrunedFiles(const std::set<int>& setFilesToPrune) const;

    /** Functions for disk access for blocks */
    bool ReadBlock(CBlock& block, const FlatFilePos& pos, const std::optional<uint256>& expected_hash = {}, bool lowprio = false, std::optional<int> expected_height = {}) const;
    bool ReadBlock(CBlock& block, const CBlockIndex& index, bool lowprio = false) const;
    bool ReadRawBlock(std::vector<uint8_t>& block, const FlatFilePos& pos, bool lowprio = false) const;
    bool ReadRawBlock(std::vector<uint8_t>& block, const CBlockIndex& index, bool lowprio = false) const;

    bool ReadBlockUndo(CBlockUndo& blockundo, const CBlockIndex& index) const;

    void CleanupBlockRevFiles() const;
};

// Calls ActivateBestChain() even if no blocks are imported.
void ImportBlocks(ChainstateManager& chainman, std::span<const fs::path> import_paths);
} // namespace node

#endif // BITCOIN_NODE_BLOCKSTORAGE_H
