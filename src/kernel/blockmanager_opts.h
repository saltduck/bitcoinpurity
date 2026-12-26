// Copyright (c) 2022 The Bitcoin Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_KERNEL_BLOCKMANAGER_OPTS_H
#define BITCOIN_KERNEL_BLOCKMANAGER_OPTS_H

#include <dbwrapper.h>
#include <kernel/notifications_interface.h>
#include <util/fs.h>

#include <cstdint>

class CChainParams;

namespace kernel {

static constexpr bool DEFAULT_XOR_BLOCKSDIR{true};

/**
 * An options struct for `BlockManager`, more ergonomically referred to as
 * `BlockManager::Options` due to the using-declaration in `BlockManager`.
 */
//! Local storage of verified ML-DSA-65 keys and signatures, doc/purity-pqc-witness-storage.md.
enum class PQStorageMode {
    OFF,   //!< Original block files only.
    SPLIT, //!< Store the bodies of sealed, buried block files apart; blocks stay complete.
    PRUNE, //!< Split, then delete the bodies.
};

//! Default number of most recent blocks whose files stay untouched.
static constexpr int DEFAULT_PQ_STORAGE_KEEP{2016};
//! Its lower bound: a node with limited service serves blocks of depth 0 to 290.
static constexpr int MIN_PQ_STORAGE_KEEP{291};

struct BlockManagerOpts {
    const CChainParams& chainparams;
    PQStorageMode pq_storage_mode{PQStorageMode::OFF};
    int pq_storage_keep{DEFAULT_PQ_STORAGE_KEEP};
    //! Test only: exit the process at this step of a storage operation,
    //! and only while it works on this block file if one is given.
    int pq_storage_crash_point{0};
    int pq_storage_crash_file{-1};
    bool use_xor{DEFAULT_XOR_BLOCKSDIR};
    uint64_t prune_target{0};
    int64_t prune_target_during_init{-1};
    bool fast_prune{false};
    const fs::path blocks_dir;
    Notifications& notifications;
    DBParams block_tree_db_params;
};

} // namespace kernel

#endif // BITCOIN_KERNEL_BLOCKMANAGER_OPTS_H
