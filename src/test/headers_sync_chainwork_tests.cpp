// Copyright (c) 2022 The Bitcoin Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <chain.h>
#include <chainparams.h>
#include <consensus/params.h>
#include <headerssync.h>
#include <pow.h>
#include <test/util/custom_testnet.h>
#include <test/util/setup_common.h>
#include <util/time.h>
#include <validation.h>

#include <deque>
#include <vector>

#include <boost/test/unit_test.hpp>

struct HeadersGeneratorSetup : public RegTestingSetup {
    /** Search for a nonce to meet (regtest) proof of work */
    void FindProofOfWork(CBlockHeader& starting_header);
    /**
     * Generate headers in a chain that build off a given starting hash, using
     * the given nVersion, advancing time by 1 second from the starting
     * prev_time, and with a fixed merkle root hash.
     */
    void GenerateHeaders(std::vector<CBlockHeader>& headers, size_t count,
            const uint256& starting_hash, const int nVersion, int prev_time,
            const uint256& merkle_root, const uint32_t nBits);
};

void HeadersGeneratorSetup::FindProofOfWork(CBlockHeader& starting_header)
{
    while (!CheckProofOfWork(starting_header.GetHash(), starting_header.nBits, Params().GetConsensus())) {
        ++(starting_header.nNonce);
    }
}

void HeadersGeneratorSetup::GenerateHeaders(std::vector<CBlockHeader>& headers,
        size_t count, const uint256& starting_hash, const int nVersion, int prev_time,
        const uint256& merkle_root, const uint32_t nBits)
{
    uint256 prev_hash = starting_hash;

    while (headers.size() < count) {
        headers.emplace_back();
        CBlockHeader& next_header = headers.back();;
        next_header.nVersion = nVersion;
        next_header.hashPrevBlock = prev_hash;
        next_header.hashMerkleRoot = merkle_root;
        next_header.nTime = prev_time+1;
        next_header.nBits = nBits;

        FindProofOfWork(next_header);
        prev_hash = next_header.GetHash();
        prev_time = next_header.nTime;
    }
    return;
}

BOOST_FIXTURE_TEST_SUITE(headers_sync_chainwork_tests, HeadersGeneratorSetup)

BOOST_AUTO_TEST_CASE(signet_presync_pins_and_shared_prefix)
{
    const CBlockIndex* start = WITH_LOCK(::cs_main, return m_node.chainman->ActiveChain().Tip());
    std::vector<CBlockHeader> headers;
    GenerateHeaders(headers, 11, start->GetBlockHash(), 0x20000000, start->nTime, uint256::ONE, start->nBits);
    auto params = Params().GetConsensus();
    params.signet_blocks = true;
    params.nPurityActivationHeight = 11;
    params.nAsertAnchorHeight = 6;
    params.hashSignetForkParent = headers[9].GetHash();
    params.hashSignetAsertAnchor = headers[5].GetHash();
    params.hashSignetAsertAnchorParent = headers[4].GetHash();
    params.hashPurityActivationBlock = uint256::ONE;
    const auto threshold = start->nChainWork + GetBlockProof(CBlockIndex(headers[0])) * 10;
    HeadersSyncState sync{0, params, start, threshold};
    auto result = sync.ProcessNextHeaders(headers, false);
    BOOST_REQUIRE(result.success);
    BOOST_CHECK_EQUAL(sync.GetPresyncHeight(), 10);
    BOOST_REQUIRE(sync.GetState() == HeadersSyncState::State::REDOWNLOAD);
    result = sync.ProcessNextHeaders(headers, false);
    BOOST_REQUIRE(result.success);
    BOOST_REQUIRE_EQUAL(result.pow_validated_headers.size(), 11);
    BOOST_CHECK_EQUAL(result.pow_validated_headers[9].GetHash(), params.hashSignetForkParent);

    params.hashSignetForkParent = uint256::ONE;
    HeadersSyncState bad_presync{0, params, start, threshold};
    BOOST_CHECK(!bad_presync.ProcessNextHeaders(headers, false).success);

    params.hashSignetForkParent = headers[9].GetHash();
    HeadersSyncState bad_redownload{0, params, start, threshold};
    BOOST_REQUIRE(bad_redownload.ProcessNextHeaders(headers, false).success);
    params.hashSignetForkParent = uint256::ONE;
    BOOST_CHECK(!bad_redownload.ProcessNextHeaders(headers, false).success);
}

// In this test, we construct two sets of headers from genesis, one with
// sufficient proof of work and one without.
// 1. We deliver the first set of headers and verify that the headers sync state
//    updates to the REDOWNLOAD phase successfully.
// 2. Then we deliver the second set of headers and verify that they fail
//    processing (presumably due to commitments not matching).
// 3. Finally, we verify that repeating with the first set of headers in both
//    phases is successful.
BOOST_AUTO_TEST_CASE(headers_sync_state)
{
    std::vector<CBlockHeader> first_chain;
    std::vector<CBlockHeader> second_chain;

    std::unique_ptr<HeadersSyncState> hss;

    const int target_blocks = 15000;
    arith_uint256 chain_work = target_blocks*2;

    // Generate headers for two different chains (using differing merkle roots
    // to ensure the headers are different).
    GenerateHeaders(first_chain, target_blocks-1, Params().GenesisBlock().GetHash(),
            Params().GenesisBlock().nVersion, Params().GenesisBlock().nTime,
            ArithToUint256(0), Params().GenesisBlock().nBits);

    GenerateHeaders(second_chain, target_blocks-2, Params().GenesisBlock().GetHash(),
            Params().GenesisBlock().nVersion, Params().GenesisBlock().nTime,
            ArithToUint256(1), Params().GenesisBlock().nBits);

    const CBlockIndex* chain_start = WITH_LOCK(::cs_main, return m_node.chainman->m_blockman.LookupBlockIndex(Params().GenesisBlock().GetHash()));
    std::vector<CBlockHeader> headers_batch;

    // Feed the first chain to HeadersSyncState, by delivering 1 header
    // initially and then the rest.
    headers_batch.insert(headers_batch.end(), std::next(first_chain.begin()), first_chain.end());

    hss.reset(new HeadersSyncState(0, Params().GetConsensus(), chain_start, chain_work));
    (void)hss->ProcessNextHeaders({first_chain.front()}, true);
    // Pretend the first header is still "full", so we don't abort.
    auto result = hss->ProcessNextHeaders(headers_batch, true);

    // This chain should look valid, and we should have met the proof-of-work
    // requirement.
    BOOST_CHECK(result.success);
    BOOST_CHECK(result.request_more);
    BOOST_CHECK(hss->GetState() == HeadersSyncState::State::REDOWNLOAD);

    // Try to sneakily feed back the second chain.
    result = hss->ProcessNextHeaders(second_chain, true);
    BOOST_CHECK(!result.success); // foiled!
    BOOST_CHECK(hss->GetState() == HeadersSyncState::State::FINAL);

    // Now try again, this time feeding the first chain twice.
    hss.reset(new HeadersSyncState(0, Params().GetConsensus(), chain_start, chain_work));
    (void)hss->ProcessNextHeaders(first_chain, true);
    BOOST_CHECK(hss->GetState() == HeadersSyncState::State::REDOWNLOAD);

    result = hss->ProcessNextHeaders(first_chain, true);
    BOOST_CHECK(result.success);
    BOOST_CHECK(!result.request_more);
    // All headers should be ready for acceptance:
    BOOST_CHECK(result.pow_validated_headers.size() == first_chain.size());
    // Nothing left for the sync logic to do:
    BOOST_CHECK(hss->GetState() == HeadersSyncState::State::FINAL);

    // Finally, verify that just trying to process the second chain would not
    // succeed (too little work)
    hss.reset(new HeadersSyncState(0, Params().GetConsensus(), chain_start, chain_work));
    BOOST_CHECK(hss->GetState() == HeadersSyncState::State::PRESYNC);
     // Pretend just the first message is "full", so we don't abort.
    (void)hss->ProcessNextHeaders({second_chain.front()}, true);
    BOOST_CHECK(hss->GetState() == HeadersSyncState::State::PRESYNC);

    headers_batch.clear();
    headers_batch.insert(headers_batch.end(), std::next(second_chain.begin(), 1), second_chain.end());
    // Tell the sync logic that the headers message was not full, implying no
    // more headers can be requested. For a low-work-chain, this should causes
    // the sync to end with no headers for acceptance.
    result = hss->ProcessNextHeaders(headers_batch, false);
    BOOST_CHECK(hss->GetState() == HeadersSyncState::State::FINAL);
    BOOST_CHECK(result.pow_validated_headers.empty());
    BOOST_CHECK(!result.request_more);
    // Nevertheless, no validation errors should have been detected with the
    // chain:
    BOOST_CHECK(result.success);
}

namespace {
// Synthetic block index around the ASERT anchor. Presync does not check
// proof of work, so headers only need correct links, times and nBits.
struct AsertIndexChain {
    const Consensus::Params& params;
    std::deque<uint256> hashes;
    std::deque<CBlockIndex> index;

    explicit AsertIndexChain(const Consensus::Params& consensus) : params{consensus} {}

    const CBlockIndex& Tip() const { return index.back(); }
    const CBlockIndex& At(int height) const { return index.at(height - index.front().nHeight); }

    // Header following `prev` at `time`, with nBits as full validation requires.
    CBlockHeader Next(const CBlockIndex& prev, int64_t time) const
    {
        CBlockHeader header;
        header.nVersion = 0x20000000;
        header.hashPrevBlock = prev.GetBlockHash();
        header.nTime = time;
        header.nBits = prev.nHeight + 1 >= params.nPurityActivationHeight ? GetNextWorkRequired(&prev, &header, params) : prev.nBits;
        return header;
    }

    void Append(const CBlockHeader& header)
    {
        hashes.push_back(header.GetHash());
        CBlockIndex& entry = index.emplace_back(header);
        entry.phashBlock = &hashes.back();
        entry.pprev = index.size() > 1 ? &index[index.size() - 2] : nullptr;
        entry.nHeight = entry.pprev ? entry.pprev->nHeight + 1 : params.nAsertAnchorHeight - 2;
        entry.nChainWork = (entry.pprev ? entry.pprev->nChainWork : arith_uint256{1} << 80) + GetBlockProof(entry);
    }
};

std::vector<CBlockHeader> HeadersAfter(const AsertIndexChain& chain, int height)
{
    std::vector<CBlockHeader> headers;
    for (int h = height + 1; h <= chain.Tip().nHeight; ++h) headers.push_back(chain.At(h).GetBlockHeader());
    return headers;
}

bool Presync(const Consensus::Params& params, const CBlockIndex& start, const std::vector<CBlockHeader>& headers)
{
    HeadersSyncState sync{0, params, &start, arith_uint256{1} << 255};
    return sync.ProcessNextHeaders(headers, true).success;
}
} // namespace

BOOST_AUTO_TEST_CASE(presync_purity_testnets)
{
    for (const int activation : {3, 144}) {
        const auto network{CustomTestParams(activation)};
        const auto& params{network->GetConsensus()};
        AsertIndexChain chain{params};
        CBlockHeader first{network->GenesisBlock().GetBlockHeader()};
        chain.Append(first);
        while (chain.Tip().nHeight <= params.nPurityActivationHeight) {
            chain.Append(chain.Next(chain.Tip(), chain.Tip().nTime + 1));
        }
        const auto& start{chain.index.front()};
        auto headers{HeadersAfter(chain, start.nHeight)};
        BOOST_CHECK(Presync(params, start, headers));
        headers.back().nBits = first.nBits;
        BOOST_CHECK(!Presync(params, start, headers));
    }
}

BOOST_AUTO_TEST_CASE(presync_requires_exact_asert_bits)
{
    const auto main_params{CreateChainParams(*m_node.args, ChainType::MAIN)};
    const Consensus::Params& params{main_params->GetConsensus()};
    AsertIndexChain chain{params};
    const int64_t now{GetTime()};
    int64_t time{now - 10 * 24 * 60 * 60};
    CBlockHeader first;
    first.nVersion = 0x20000000;
    first.nTime = time;
    first.nBits = 0x1702c4e4;
    chain.Append(first);
    while (chain.Tip().nHeight < params.nPurityActivationHeight + 8) {
        time += 600;
        chain.Append(chain.Next(chain.Tip(), time));
    }
    const uint32_t pow_limit_bits{UintToArith256(params.powLimit).GetCompact()};
    const int activation{params.nPurityActivationHeight};

    for (const int start_height : {params.nAsertAnchorHeight - 2, activation + 3}) {
        const CBlockIndex& start{chain.At(start_height)};
        auto headers{HeadersAfter(chain, start_height)};
        BOOST_CHECK(Presync(params, start, headers));

        auto cheap{headers};
        cheap.back().nBits = pow_limit_bits;
        BOOST_CHECK(!Presync(params, start, cheap));
    }

    // A minimum-difficulty header right after the start is rejected as well.
    CBlockHeader cheap_next{chain.Next(chain.Tip(), time + 600)};
    cheap_next.nBits = pow_limit_bits;
    BOOST_CHECK(Presync(params, chain.Tip(), {chain.Next(chain.Tip(), time + 600)}));
    BOOST_CHECK(!Presync(params, chain.Tip(), {cheap_next}));

    // Future timestamps would lower ASERT difficulty; they are rejected.
    BOOST_CHECK(!Presync(params, chain.Tip(), {chain.Next(chain.Tip(), now + MAX_FUTURE_BLOCK_TIME + 600)}));
    BOOST_CHECK(Presync(params, chain.Tip(), {chain.Next(chain.Tip(), now + MAX_FUTURE_BLOCK_TIME - 600)}));

    // The activation block may be harder than required, as in full validation.
    const CBlockIndex& before_activation{chain.At(activation - 1)};
    CBlockHeader harder{chain.At(activation).GetBlockHeader()};
    arith_uint256 target;
    target.SetCompact(harder.nBits);
    target >>= 1;
    harder.nBits = target.GetCompact();
    BOOST_CHECK(Presync(params, before_activation, {harder}));
    harder.nBits = pow_limit_bits;
    BOOST_CHECK(!Presync(params, before_activation, {harder}));
}

BOOST_AUTO_TEST_CASE(redownload_requires_exact_asert_bits)
{
    const auto main_params{CreateChainParams(*m_node.args, ChainType::MAIN)};
    const Consensus::Params& params{main_params->GetConsensus()};
    AsertIndexChain chain{params};
    int64_t time{GetTime() - 10 * 24 * 60 * 60};
    CBlockHeader first;
    first.nVersion = 0x20000000;
    first.nTime = time;
    first.nBits = 0x1702c4e4;
    chain.Append(first);
    while (chain.Tip().nHeight < params.nPurityActivationHeight + 3) {
        time += 600;
        chain.Append(chain.Next(chain.Tip(), time));
    }
    const CBlockIndex& start{chain.Tip()};
    const CBlockHeader next{chain.Next(start, time + 600)};
    HeadersSyncState sync{0, params, &start, start.nChainWork + GetBlockProof(CBlockIndex{next})};
    BOOST_REQUIRE(sync.ProcessNextHeaders({next}, true).success);
    BOOST_REQUIRE(sync.GetState() == HeadersSyncState::State::REDOWNLOAD);

    CBlockHeader cheap{next};
    cheap.nBits = UintToArith256(params.powLimit).GetCompact();
    BOOST_CHECK(!sync.ProcessNextHeaders({cheap}, true).success);
}

BOOST_AUTO_TEST_SUITE_END()
