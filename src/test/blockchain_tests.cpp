// Copyright (c) 2017-2022 The Bitcoin Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <boost/test/unit_test.hpp>

#include <chain.h>
#include <consensus/merkle.h>
#include <node/blockstorage.h>
#include <pow.h>
#include <rpc/blockchain.h>
#include <sync.h>
#include <test/util/setup_common.h>
#include <util/string.h>
#include <validation.h>
#include <validationinterface.h>

#include <atomic>
#include <cstdlib>
#include <memory>
#include <utility>
#include <vector>

using util::ToString;

/* Equality between doubles is imprecise. Comparison should be done
 * with a small threshold of tolerance, rather than exact equality.
 */
static bool DoubleEquals(double a, double b, double epsilon)
{
    return std::abs(a - b) < epsilon;
}

static CBlockIndex* CreateBlockIndexWithNbits(uint32_t nbits)
{
    CBlockIndex* block_index = new CBlockIndex();
    block_index->nHeight = 46367;
    block_index->nTime = 1269211443;
    block_index->nBits = nbits;
    return block_index;
}

static void RejectDifficultyMismatch(double difficulty, double expected_difficulty) {
     BOOST_CHECK_MESSAGE(
        DoubleEquals(difficulty, expected_difficulty, 0.00001),
        "Difficulty was " + ToString(difficulty)
            + " but was expected to be " + ToString(expected_difficulty));
}

/* Given a BlockIndex with the provided nbits,
 * verify that the expected difficulty results.
 */
static void TestDifficulty(uint32_t nbits, double expected_difficulty)
{
    CBlockIndex* block_index = CreateBlockIndexWithNbits(nbits);
    double difficulty = GetDifficulty(*block_index);
    delete block_index;

    RejectDifficultyMismatch(difficulty, expected_difficulty);
}

BOOST_FIXTURE_TEST_SUITE(blockchain_tests, BasicTestingSetup)

BOOST_AUTO_TEST_CASE(get_difficulty_for_very_low_target)
{
    TestDifficulty(0x1f111111, 0.000001);
}

BOOST_AUTO_TEST_CASE(get_difficulty_for_low_target)
{
    TestDifficulty(0x1ef88f6f, 0.000016);
}

BOOST_AUTO_TEST_CASE(get_difficulty_for_mid_target)
{
    TestDifficulty(0x1df88f6f, 0.004023);
}

BOOST_AUTO_TEST_CASE(get_difficulty_for_high_target)
{
    TestDifficulty(0x1cf88f6f, 1.029916);
}

BOOST_AUTO_TEST_CASE(get_difficulty_for_very_high_target)
{
    TestDifficulty(0x12345678, 5913134931067755359633408.0);
}

//! Prune chain from height down to genesis block and check that
//! GetPruneHeight returns the correct value
static void CheckGetPruneHeight(node::BlockManager& blockman, CChain& chain, int height) EXCLUSIVE_LOCKS_REQUIRED(::cs_main)
{
    AssertLockHeld(::cs_main);

    // Emulate pruning all blocks from `height` down to the genesis block
    // by unsetting the `BLOCK_HAVE_DATA` flag from `nStatus`
    for (CBlockIndex* it{chain[height]}; it != nullptr && it->nHeight > 0; it = it->pprev) {
        it->nStatus &= ~BLOCK_HAVE_DATA;
    }

    const auto prune_height{GetPruneHeight(blockman, chain)};
    BOOST_REQUIRE(prune_height.has_value());
    BOOST_CHECK_EQUAL(*prune_height, height);
}

BOOST_FIXTURE_TEST_CASE(get_prune_height, TestChain100Setup)
{
    LOCK(::cs_main);
    auto& chain = m_node.chainman->ActiveChain();
    auto& blockman = m_node.chainman->m_blockman;

    // Fresh chain of 100 blocks without any pruned blocks, so std::nullopt should be returned
    BOOST_CHECK(!GetPruneHeight(blockman, chain).has_value());

    // Start pruning
    CheckGetPruneHeight(blockman, chain, 1);
    CheckGetPruneHeight(blockman, chain, 99);
    CheckGetPruneHeight(blockman, chain, 100);
}

BOOST_AUTO_TEST_CASE(num_chain_tx_max)
{
    LOCK(::cs_main);
    CBlockIndex block_index{};
    block_index.m_chain_tx_count = std::numeric_limits<uint64_t>::max();
    BOOST_CHECK_EQUAL(block_index.m_chain_tx_count, std::numeric_limits<uint64_t>::max());
}

BOOST_FIXTURE_TEST_CASE(invalidate_block, TestChain100Setup)
{
    auto& chainman = *m_node.chainman;
    auto& chainstate = chainman.ActiveChainstate();
    auto& blockman = chainman.m_blockman;
    std::vector<std::pair<CBlockIndex*, uint32_t>> original;
    {
        LOCK(cs_main);
        for (auto* block = chainstate.m_chain.Tip(); block; block = block->pprev) {
            original.emplace_back(block, block->nStatus);
        }
        BOOST_REQUIRE(blockman.WriteBlockIndexDB());
    }
    auto* tip = original.front().first;
    auto* target = tip->GetAncestor(tip->nHeight - 10);
    BlockValidationState state;
    BOOST_REQUIRE(chainstate.InvalidateBlock(state, target));
    BOOST_REQUIRE(state.IsValid());
    {
        LOCK(cs_main);
        BOOST_CHECK(chainstate.m_chain.Tip() == target->pprev);
        for (const auto& [block, status] : original) {
            const uint32_t failure = block->nHeight > target->nHeight ? uint32_t{BLOCK_FAILED_CHILD} :
                block == target ? uint32_t{BLOCK_FAILED_VALID} : uint32_t{0};
            BOOST_CHECK_EQUAL(block->nStatus, status | failure);
        }
    }
    BOOST_REQUIRE(chainstate.InvalidateBlock(state, tip));
    {
        LOCK(cs_main);
        BOOST_CHECK_EQUAL(tip->nStatus & BLOCK_FAILED_MASK, BLOCK_FAILED_CHILD);
        BOOST_CHECK(!chainman.m_failed_blocks.contains(tip));
        BOOST_REQUIRE(blockman.WriteBlockIndexDB());
        node::BlockMap reloaded;
        BOOST_REQUIRE(blockman.m_block_tree_db->LoadBlockIndexGuts(chainman.GetConsensus(), [&](const uint256& hash) -> CBlockIndex* {
            if (hash.IsNull()) return nullptr;
            auto [it, inserted] = reloaded.try_emplace(hash);
            it->second.phashBlock = &it->first;
            return &it->second;
        }, m_interrupt));
        for (const auto& [block, status] : original) {
            BOOST_CHECK_EQUAL(reloaded.at(block->GetBlockHash()).nStatus, block->nStatus);
        }
        chainstate.ResetBlockFailureFlags(target);
        for (const auto& [block, status] : original) {
            BOOST_CHECK_EQUAL(block->nStatus, status);
            BOOST_CHECK(!chainman.m_failed_blocks.contains(block));
        }
        BOOST_CHECK(chainstate.setBlockIndexCandidates.contains(tip));
    }
    BOOST_REQUIRE(chainstate.ActivateBestChain(state));
    BOOST_CHECK(WITH_LOCK(cs_main, return chainstate.m_chain.Tip()) == tip);
}

namespace {
//! Delivers the data of previously announced side-chain blocks from the
//! validation interface queue, i.e. while InvalidateBlock() has released
//! cs_main between two disconnects.
struct DeliverBlocksOnDisconnect final : public CValidationInterface {
    ChainstateManager& m_chainman;
    std::vector<std::shared_ptr<const CBlock>> m_blocks;
    std::atomic<int> m_delivered_at_height{-1};

    DeliverBlocksOnDisconnect(ChainstateManager& chainman, std::vector<std::shared_ptr<const CBlock>> blocks)
        : m_chainman{chainman}, m_blocks{std::move(blocks)} {}

    void BlockDisconnected(const std::shared_ptr<const CBlock>&, const CBlockIndex* pindex) override
    {
        if (m_delivered_at_height != -1) return;
        LOCK(cs_main);
        for (const auto& block : m_blocks) {
            BlockValidationState state;
            CBlockIndex* index{nullptr};
            BOOST_REQUIRE(m_chainman.AcceptBlock(block, state, &index, /*fRequested=*/true, nullptr, nullptr, /*min_pow_checked=*/true));
        }
        m_delivered_at_height = pindex->nHeight;
    }
};
} // namespace

// Regression test for a CheckBlockIndex() failure seen in feature_pruning.py:
// data for side-chain blocks whose headers were already known arrived while
// InvalidateBlock() was disconnecting. At arrival they had less work than the
// then-current tip, so they were not added to setBlockIndexCandidates, and
// InvalidateBlock() had only cached blocks that already had their data, so it
// did not add them either once the tip dropped below their work.
BOOST_FIXTURE_TEST_CASE(invalidate_block_with_concurrent_side_block_data, TestChain100Setup)
{
    auto& chainman = *m_node.chainman;
    auto& chainstate = chainman.ActiveChainstate();
    constexpr int FORK_HEIGHT{19};
    constexpr int SIDE_BLOCKS{6};

    std::vector<std::shared_ptr<const CBlock>> side_blocks;
    std::vector<CBlockHeader> side_headers;
    CBlockIndex* invalidate_target;
    {
        LOCK(cs_main);
        invalidate_target = chainstate.m_chain[FORK_HEIGHT + 1];
        const CBlockIndex* fork_point{chainstate.m_chain[FORK_HEIGHT]};
        uint256 prev_hash{fork_point->GetBlockHash()};
        int64_t prev_time{fork_point->GetBlockTime()};
        for (int height = FORK_HEIGHT + 1; height <= FORK_HEIGHT + SIDE_BLOCKS; ++height) {
            CBlock block = CreateBlock({}, CScript() << OP_TRUE, chainstate);
            block.hashPrevBlock = prev_hash;
            block.nTime = prev_time + 1;
            CMutableTransaction coinbase(*block.vtx[0]);
            coinbase.vin[0].scriptSig = CScript() << height << std::vector<unsigned char>{'s', 'i', 'd', 'e'};
            block.vtx[0] = MakeTransactionRef(coinbase);
            block.hashMerkleRoot = BlockMerkleRoot(block);
            block.nNonce = 0;
            while (!CheckProofOfWork(block.GetHash(), block.nBits, chainman.GetConsensus())) ++block.nNonce;
            prev_hash = block.GetHash();
            prev_time = block.nTime;
            side_headers.push_back(block.GetBlockHeader());
            side_blocks.push_back(std::make_shared<const CBlock>(block));
        }
    }

    // Only the headers are known when InvalidateBlock() starts.
    BlockValidationState state;
    BOOST_REQUIRE(chainman.ProcessNewBlockHeaders(side_headers, /*min_pow_checked=*/true, state));
    BOOST_REQUIRE(state.IsValid());

    auto deliverer{std::make_shared<DeliverBlocksOnDisconnect>(chainman, side_blocks)};
    m_node.validation_signals->RegisterSharedValidationInterface(deliverer);
    // This used to trip the setBlockIndexCandidates assertion in the
    // CheckBlockIndex() call at the end of the disconnect loop.
    BOOST_REQUIRE(chainstate.InvalidateBlock(state, invalidate_target));
    BOOST_REQUIRE(state.IsValid());
    m_node.validation_signals->SyncWithValidationInterfaceQueue();
    m_node.validation_signals->UnregisterSharedValidationInterface(deliverer);

    const CBlockIndex* side_tip{WITH_LOCK(cs_main, return chainman.m_blockman.LookupBlockIndex(side_blocks.back()->GetHash()))};
    BOOST_REQUIRE(side_tip);
    {
        LOCK(cs_main);
        // The data must have arrived while the tip still had more work than
        // the side chain, otherwise this test does not cover the race.
        BOOST_REQUIRE_GT(deliverer->m_delivered_at_height.load(), FORK_HEIGHT + SIDE_BLOCKS);
        BOOST_CHECK(chainstate.m_chain.Tip() == invalidate_target->pprev);
        BOOST_CHECK(chainstate.setBlockIndexCandidates.contains(const_cast<CBlockIndex*>(side_tip)));
    }
    BOOST_REQUIRE(chainstate.ActivateBestChain(state));
    BOOST_CHECK(WITH_LOCK(cs_main, return chainstate.m_chain.Tip()) == side_tip);
}

struct FailureFlagsTestingSetup : TestChain100Setup {
    std::pair<CBlockIndex*, CBlockIndex*> AcceptFork()
    {
        auto& chainman = *m_node.chainman;
        auto& chainstate = chainman.ActiveChainstate();
        auto* prev = WITH_LOCK(cs_main, return chainstate.m_chain[95]);
        CBlockIndex* root{nullptr};
        for (int height = 96; height <= 102; ++height) {
            CBlock block = CreateBlock({}, CScript() << OP_TRUE, chainstate);
            block.hashPrevBlock = prev->GetBlockHash();
            block.nTime = prev->GetBlockTime() + 1;
            CMutableTransaction coinbase(*block.vtx[0]);
            coinbase.vin[0].scriptSig = CScript() << height << OP_0;
            block.vtx[0] = MakeTransactionRef(coinbase);
            block.hashMerkleRoot = BlockMerkleRoot(block);
            block.nNonce = 0;
            while (!CheckProofOfWork(block.GetHash(), block.nBits, chainman.GetConsensus())) ++block.nNonce;
            BlockValidationState state;
            LOCK(cs_main);
            BOOST_REQUIRE(chainman.AcceptBlock(std::make_shared<const CBlock>(block), state, &prev, true, nullptr, nullptr, true));
            if (!root) root = prev;
        }
        return {root, prev};
    }
};

BOOST_FIXTURE_TEST_CASE(invalidate_inactive_block, FailureFlagsTestingSetup)
{
    auto& chainman = *m_node.chainman;
    auto& chainstate = chainman.ActiveChainstate();
    auto [root, tip] = AcceptFork();
    auto* active_tip = WITH_LOCK(cs_main, return chainstate.m_chain.Tip());
    std::vector<std::pair<CBlockIndex*, uint32_t>> original;
    {
        LOCK(cs_main);
        for (auto* block = tip; block != root->pprev; block = block->pprev) {
            original.emplace_back(block, block->nStatus);
        }
        chainstate.SetBlockFailureFlags(root);
        BOOST_CHECK_EQUAL(root->nStatus & BLOCK_FAILED_MASK, 0);
        chainstate.ResetBlockFailureFlags(root);
        BOOST_REQUIRE(chainman.m_blockman.WriteBlockIndexDB());
    }
    BlockValidationState state;
    BOOST_REQUIRE(chainstate.InvalidateBlock(state, tip));
    BOOST_CHECK_EQUAL(WITH_LOCK(cs_main, return tip->nStatus & BLOCK_FAILED_MASK), BLOCK_FAILED_VALID);
    BOOST_REQUIRE(chainstate.InvalidateBlock(state, root));
    {
        LOCK(cs_main);
        BOOST_CHECK(chainstate.m_chain.Tip() == active_tip);
        BOOST_CHECK_EQUAL(root->nStatus & BLOCK_FAILED_MASK, BLOCK_FAILED_VALID);
        for (auto* block = tip; block != root; block = block->pprev) {
            BOOST_CHECK_EQUAL(block->nStatus & BLOCK_FAILED_MASK, BLOCK_FAILED_CHILD);
        }
        BOOST_REQUIRE(chainman.m_blockman.WriteBlockIndexDB());
        for (auto* block = tip; block != root->pprev; block = block->pprev) {
            CDiskBlockIndex disk_index;
            BOOST_REQUIRE(chainman.m_blockman.m_block_tree_db->Read(std::make_pair(uint8_t{'b'}, block->GetBlockHash()), disk_index));
            BOOST_CHECK_EQUAL(disk_index.nStatus, block->nStatus);
        }
        BOOST_CHECK_EQUAL(root->pprev->nStatus & BLOCK_FAILED_MASK, 0);
        for (const auto& [block, status] : original) {
            BOOST_CHECK_EQUAL(block->nStatus & ~BLOCK_FAILED_MASK, status);
        }
        chainstate.ResetBlockFailureFlags(root);
        BOOST_CHECK(chainstate.setBlockIndexCandidates.contains(tip));
    }
    BOOST_REQUIRE(chainstate.ActivateBestChain(state));
    BOOST_CHECK(WITH_LOCK(cs_main, return chainstate.m_chain.Tip()) == tip);
}

BOOST_FIXTURE_TEST_CASE(invalidate_parked_branch, FailureFlagsTestingSetup)
{
    auto& chainstate = m_node.chainman->ActiveChainstate();
    auto [root, tip] = AcceptFork();
    auto* active_tip = WITH_LOCK(cs_main, return chainstate.m_chain.Tip());
    BlockValidationState state;
    BOOST_REQUIRE(chainstate.ParkBlock(state, root));
    BOOST_REQUIRE(chainstate.ActivateBestChain(state));
    {
        LOCK(cs_main);
        BOOST_REQUIRE(root->nStatus & BLOCK_PARKED);
        BOOST_REQUIRE(tip->nStatus & BLOCK_PARKED_CHILD);
        BOOST_CHECK_EQUAL(root->nStatus & BLOCK_FAILED_MASK, 0);
        BOOST_CHECK_EQUAL(tip->nStatus & BLOCK_FAILED_MASK, 0);
    }
    BOOST_REQUIRE(chainstate.InvalidateBlock(state, active_tip->GetAncestor(96)));
    {
        LOCK(cs_main);
        for (auto* block = tip; block != root->pprev; block = block->pprev) {
            BOOST_CHECK(!chainstate.setBlockIndexCandidates.contains(block));
            BOOST_CHECK(block->nStatus & BLOCK_PARKED_MASK);
        }
        chainstate.ResetBlockFailureFlags(active_tip->GetAncestor(96));
    }
    BOOST_REQUIRE(chainstate.ActivateBestChain(state));
    BOOST_REQUIRE(chainstate.InvalidateBlock(state, tip));
    BOOST_REQUIRE(chainstate.InvalidateBlock(state, root));
    BOOST_REQUIRE(chainstate.InvalidateBlock(state, tip));
    {
        LOCK(cs_main);
        BOOST_CHECK_EQUAL(root->nStatus & BLOCK_FAILED_MASK, BLOCK_FAILED_VALID);
        BOOST_CHECK_EQUAL(tip->nStatus & BLOCK_FAILED_MASK, BLOCK_FAILED_CHILD);
        chainstate.ResetBlockFailureFlags(root);
        for (auto* block = tip; block != root->pprev; block = block->pprev) {
            BOOST_CHECK_EQUAL(block->nStatus & BLOCK_FAILED_MASK, 0);
            BOOST_CHECK(block->nStatus & BLOCK_PARKED_MASK);
            BOOST_CHECK(!chainstate.setBlockIndexCandidates.contains(block));
        }
    }
    BOOST_REQUIRE(chainstate.ActivateBestChain(state));
    BOOST_CHECK(WITH_LOCK(cs_main, return chainstate.m_chain.Tip()) == active_tip);
    WITH_LOCK(cs_main, chainstate.UnparkBlock(root));
    BOOST_CHECK(WITH_LOCK(cs_main, return chainstate.setBlockIndexCandidates.contains(tip)));
    BOOST_REQUIRE(chainstate.ActivateBestChain(state));
    {
        LOCK(cs_main);
        BOOST_CHECK(chainstate.m_chain.Tip() == tip);
        BOOST_CHECK_EQUAL(root->nStatus & BLOCK_PARKED_MASK, 0);
        BOOST_CHECK_EQUAL(tip->nStatus & BLOCK_PARKED_MASK, 0);
    }
}

BOOST_FIXTURE_TEST_CASE(invalidate_with_parked_ancestor, FailureFlagsTestingSetup)
{
    auto& chainstate = m_node.chainman->ActiveChainstate();
    auto [root, tip] = AcceptFork();
    auto* target = WITH_LOCK(cs_main, return chainstate.m_chain[96]);
    BlockValidationState state;
    BOOST_REQUIRE(chainstate.ParkBlock(state, root));
    BOOST_REQUIRE(WITH_LOCK(cs_main, return !(tip->nStatus & BLOCK_PARKED_MASK)));
    BOOST_REQUIRE(chainstate.InvalidateBlock(state, target));
    {
        LOCK(cs_main);
        for (auto* block = tip; block != root->pprev; block = block->pprev) {
            BOOST_CHECK(!chainstate.setBlockIndexCandidates.contains(block));
            BOOST_CHECK_EQUAL(block->nStatus & BLOCK_FAILED_MASK, 0);
        }
        BOOST_CHECK(root->nStatus & BLOCK_PARKED);
    }
}

BOOST_FIXTURE_TEST_CASE(reconsider_header_restores_ancestors, TestChain100Setup)
{
    auto& chainman = *m_node.chainman;
    auto& chainstate = chainman.ActiveChainstate();
    auto& blockman = chainman.m_blockman;
    auto* tip = WITH_LOCK(cs_main, return chainstate.m_chain.Tip());
    const CBlockHeader header = CreateBlock({}, CScript() << OP_TRUE, chainstate);
    BlockValidationState state;
    BOOST_REQUIRE(chainman.ProcessNewBlockHeaders({&header, 1}, true, state));
    auto* header_index = WITH_LOCK(cs_main, return blockman.LookupBlockIndex(header.GetHash()));
    auto* target = tip->GetAncestor(90);
    BOOST_REQUIRE(chainstate.InvalidateBlock(state, target));
    {
        LOCK(cs_main);
        BOOST_REQUIRE(!chainstate.setBlockIndexCandidates.contains(tip));
        BOOST_REQUIRE(blockman.WriteBlockIndexDB());
        chainstate.ResetBlockFailureFlags(header_index);
        BOOST_CHECK(chainstate.setBlockIndexCandidates.contains(tip));
        BOOST_CHECK(!chainstate.setBlockIndexCandidates.contains(header_index));
        BOOST_REQUIRE(blockman.WriteBlockIndexDB());
        for (auto* block = header_index; block != target->pprev; block = block->pprev) {
            BOOST_CHECK_EQUAL(block->nStatus & BLOCK_FAILED_MASK, 0);
            BOOST_CHECK(!chainman.m_failed_blocks.contains(block));
            CDiskBlockIndex disk_index;
            BOOST_REQUIRE(blockman.m_block_tree_db->Read(std::make_pair(uint8_t{'b'}, block->GetBlockHash()), disk_index));
            BOOST_CHECK_EQUAL(disk_index.nStatus, block->nStatus);
        }
        chainman.RecalculateBestHeader();
    }
    BOOST_REQUIRE(chainstate.ActivateBestChain(state));
    BOOST_CHECK(WITH_LOCK(cs_main, return chainstate.m_chain.Tip()) == tip);
    {
        LOCK(cs_main);
        const auto candidates = chainstate.setBlockIndexCandidates;
        chainstate.ResetBlockFailureFlags(header_index);
        chainstate.ResetBlockFailureFlags(header_index);
        BOOST_CHECK(chainstate.setBlockIndexCandidates == candidates);
        BOOST_CHECK_EQUAL(header_index->nStatus, BLOCK_VALID_TREE);
    }
}

BOOST_FIXTURE_TEST_CASE(reconsider_preserves_invalid_sibling, FailureFlagsTestingSetup)
{
    auto& chainman = *m_node.chainman;
    auto& chainstate = chainman.ActiveChainstate();
    auto [root, tip] = AcceptFork();
    auto* active_tip = WITH_LOCK(cs_main, return chainstate.m_chain.Tip());
    BlockValidationState state;
    BOOST_REQUIRE(chainstate.InvalidateBlock(state, tip));
    BOOST_REQUIRE(chainstate.InvalidateBlock(state, root->pprev));
    {
        LOCK(cs_main);
        BOOST_REQUIRE_EQUAL(root->nStatus & BLOCK_FAILED_MASK, BLOCK_FAILED_CHILD);
        BOOST_REQUIRE_EQUAL(tip->nStatus & BLOCK_FAILED_MASK, BLOCK_FAILED_CHILD);
        BOOST_CHECK(!chainman.m_failed_blocks.contains(tip));
        chainstate.ResetBlockFailureFlags(active_tip);
        BOOST_REQUIRE_EQUAL(root->nStatus & BLOCK_FAILED_MASK, BLOCK_FAILED_VALID);
        BOOST_CHECK_EQUAL(tip->nStatus & BLOCK_FAILED_MASK, BLOCK_FAILED_CHILD);
        BOOST_CHECK(chainman.m_failed_blocks.contains(root));
        BOOST_CHECK(!chainman.m_failed_blocks.contains(tip));
        BOOST_CHECK_EQUAL(root->pprev->nStatus & BLOCK_FAILED_MASK, 0);
        chainman.RecalculateBestHeader();
    }
    BOOST_REQUIRE(chainstate.ActivateBestChain(state));
    BOOST_CHECK(WITH_LOCK(cs_main, return chainstate.m_chain.Tip()) == active_tip);
    {
        LOCK(cs_main);
        const auto root_status = root->nStatus;
        chainstate.ResetBlockFailureFlags(active_tip);
        BOOST_CHECK_EQUAL(root->nStatus, root_status);
        BOOST_REQUIRE(chainman.m_blockman.WriteBlockIndexDB());
        CDiskBlockIndex disk_index;
        BOOST_REQUIRE(chainman.m_blockman.m_block_tree_db->Read(std::make_pair(uint8_t{'b'}, root->GetBlockHash()), disk_index));
        BOOST_CHECK_EQUAL(disk_index.nStatus, root_status);
        chainstate.ResetBlockFailureFlags(tip);
        BOOST_CHECK_EQUAL(root->nStatus & BLOCK_FAILED_MASK, 0);
        BOOST_CHECK_EQUAL(tip->nStatus & BLOCK_FAILED_MASK, 0);
        BOOST_CHECK(!chainman.m_failed_blocks.contains(root));
        chainman.RecalculateBestHeader();
    }
    BOOST_REQUIRE(chainstate.ActivateBestChain(state));
    BOOST_CHECK(WITH_LOCK(cs_main, return chainstate.m_chain.Tip()) == tip);
}

BOOST_FIXTURE_TEST_CASE(reconsider_parked_header, FailureFlagsTestingSetup)
{
    auto& chainman = *m_node.chainman;
    auto& chainstate = chainman.ActiveChainstate();
    auto [root, tip] = AcceptFork();
    auto* active_tip = WITH_LOCK(cs_main, return chainstate.m_chain.Tip());
    CBlockHeader header = CreateBlock({}, CScript() << OP_TRUE, chainstate);
    header.hashPrevBlock = tip->GetBlockHash();
    header.nTime = tip->GetBlockTime() + 1;
    header.nNonce = 0;
    while (!CheckProofOfWork(header.GetHash(), header.nBits, chainman.GetConsensus())) ++header.nNonce;
    BlockValidationState state;
    BOOST_REQUIRE(chainman.ProcessNewBlockHeaders({&header, 1}, true, state));
    auto* header_index = WITH_LOCK(cs_main, return chainman.m_blockman.LookupBlockIndex(header.GetHash()));
    BOOST_REQUIRE(chainstate.ParkBlock(state, root));
    BOOST_REQUIRE(chainstate.InvalidateBlock(state, root));
    {
        LOCK(cs_main);
        BOOST_REQUIRE(chainman.m_failed_blocks.contains(root));
        BOOST_REQUIRE_EQUAL(root->nStatus & (BLOCK_FAILED_MASK | BLOCK_PARKED_MASK), BLOCK_FAILED_VALID | BLOCK_PARKED);
        chainstate.UnparkBlock(root);
        BOOST_CHECK_EQUAL(root->nStatus & BLOCK_FAILED_MASK, BLOCK_FAILED_VALID);
        BOOST_CHECK_EQUAL(tip->nStatus & BLOCK_FAILED_MASK, BLOCK_FAILED_CHILD);
        BOOST_CHECK(chainman.m_failed_blocks.contains(root));
    }
    BOOST_REQUIRE(chainstate.ActivateBestChain(state));
    BOOST_CHECK(WITH_LOCK(cs_main, return chainstate.m_chain.Tip()) == active_tip);
    BOOST_REQUIRE(chainstate.ParkBlock(state, root));
    {
        LOCK(cs_main);
        BOOST_REQUIRE_EQUAL(tip->nStatus & BLOCK_PARKED_MASK, 0);
        chainstate.ResetBlockFailureFlags(header_index);
        BOOST_CHECK(!chainman.m_failed_blocks.contains(root));
        BOOST_CHECK_EQUAL(root->nStatus & BLOCK_PARKED_MASK, BLOCK_PARKED);
        BOOST_CHECK_EQUAL(tip->nStatus & BLOCK_PARKED_MASK, BLOCK_PARKED_CHILD);
        for (auto* block = header_index; block != root->pprev; block = block->pprev) {
            BOOST_CHECK_EQUAL(block->nStatus & BLOCK_FAILED_MASK, 0);
            BOOST_CHECK(!chainstate.setBlockIndexCandidates.contains(block));
        }
    }
    BOOST_REQUIRE(chainstate.ActivateBestChain(state));
    BOOST_CHECK(WITH_LOCK(cs_main, return chainstate.m_chain.Tip()) == active_tip);
    WITH_LOCK(cs_main, chainstate.UnparkBlock(header_index));
    BOOST_CHECK(WITH_LOCK(cs_main, return chainstate.setBlockIndexCandidates.contains(tip)));
    BOOST_REQUIRE(chainstate.ActivateBestChain(state));
    {
        LOCK(cs_main);
        BOOST_CHECK(chainstate.m_chain.Tip() == tip);
        BOOST_CHECK_EQUAL(root->nStatus & BLOCK_PARKED_MASK, 0);
        BOOST_CHECK_EQUAL(tip->nStatus & BLOCK_PARKED_MASK, 0);
    }
}

BOOST_FIXTURE_TEST_CASE(reconsider_preserves_parked_sibling, FailureFlagsTestingSetup)
{
    auto& chainman = *m_node.chainman;
    auto& chainstate = chainman.ActiveChainstate();
    auto [root, tip] = AcceptFork();
    auto* active_tip = WITH_LOCK(cs_main, return chainstate.m_chain.Tip());
    BlockValidationState state;
    BOOST_REQUIRE(chainstate.ParkBlock(state, root));
    BOOST_REQUIRE(chainstate.InvalidateBlock(state, root->pprev));
    {
        LOCK(cs_main);
        chainstate.ResetBlockFailureFlags(active_tip);
        BOOST_CHECK_EQUAL(root->nStatus & (BLOCK_FAILED_MASK | BLOCK_PARKED_MASK), BLOCK_FAILED_VALID | BLOCK_PARKED);
        BOOST_CHECK_EQUAL(tip->nStatus & (BLOCK_FAILED_MASK | BLOCK_PARKED_MASK), BLOCK_FAILED_CHILD | BLOCK_PARKED_CHILD);
        chainstate.UnparkBlock(tip);
        BOOST_CHECK_EQUAL(root->nStatus & BLOCK_FAILED_MASK, BLOCK_FAILED_VALID);
        BOOST_CHECK_EQUAL(tip->nStatus & BLOCK_FAILED_MASK, BLOCK_FAILED_CHILD);
        BOOST_CHECK_EQUAL(root->nStatus & BLOCK_PARKED_MASK, 0);
        BOOST_CHECK_EQUAL(tip->nStatus & BLOCK_PARKED_MASK, 0);
        chainman.RecalculateBestHeader();
    }
    BOOST_REQUIRE(chainstate.ActivateBestChain(state));
    BOOST_CHECK(WITH_LOCK(cs_main, return chainstate.m_chain.Tip()) == active_tip);
    {
        LOCK(cs_main);
        chainstate.ResetBlockFailureFlags(tip);
        BOOST_CHECK(!chainman.m_failed_blocks.contains(root));
        chainman.RecalculateBestHeader();
    }
    BOOST_REQUIRE(chainstate.ActivateBestChain(state));
    BOOST_CHECK(WITH_LOCK(cs_main, return chainstate.m_chain.Tip()) == tip);
}

BOOST_AUTO_TEST_SUITE_END()
