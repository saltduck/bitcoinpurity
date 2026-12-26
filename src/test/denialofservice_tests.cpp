// Copyright (c) 2011-2022 The Bitcoin Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

// Unit tests for denial-of-service detection/prevention code

#include <banman.h>
#include <chainparams.h>
#include <addresstype.h>
#include <common/args.h>
#include <key.h>
#include <net.h>
#include <net_processing.h>
#include <pow.h>
#include <primitives/block.h>
#include <primitives/transaction.h>
#include <protocol.h>
#include <pubkey.h>
#include <script/sign.h>
#include <script/signingprovider.h>
#include <serialize.h>
#include <streams.h>
#include <test/util/net.h>
#include <test/util/random.h>
#include <test/util/setup_common.h>
#include <util/string.h>
#include <util/strencodings.h>
#include <util/time.h>
#include <validation.h>

#include <algorithm>
#include <array>
#include <stdint.h>
#include <vector>

#include <boost/test/unit_test.hpp>

static CService ip(uint32_t i)
{
    struct in_addr s;
    s.s_addr = i;
    return CService(CNetAddr(s), Params().GetDefaultPort());
}

BOOST_FIXTURE_TEST_SUITE(denialofservice_tests, TestingSetup)

// Test eviction of an outbound peer whose chain never advances
// Mock a node connection, and use mocktime to simulate a peer
// which never sends any headers messages.  PeerManager should
// decide to evict that outbound peer, after the appropriate timeouts.
// Note that we protect 4 outbound nodes from being subject to
// this logic; this test takes advantage of that protection only
// being applied to nodes which send headers with sufficient
// work.
BOOST_AUTO_TEST_CASE(outbound_slow_chain_eviction)
{
    LOCK(NetEventsInterface::g_msgproc_mutex);

    ConnmanTestMsg& connman = static_cast<ConnmanTestMsg&>(*m_node.connman);
    // Disable inactivity checks for this test to avoid interference
    connman.SetPeerConnectTimeout(99999s);
    PeerManager& peerman = *m_node.peerman;

    // Mock an outbound peer
    CAddress addr1(ip(0xa0b0c001), NODE_NONE);
    NodeId id{0};
    CNode dummyNode1{id++,
                     /*sock=*/nullptr,
                     addr1,
                     /*nKeyedNetGroupIn=*/0,
                     /*nLocalHostNonceIn=*/0,
                     CAddress(),
                     /*addrNameIn=*/"",
                     ConnectionType::OUTBOUND_FULL_RELAY,
                     /*inbound_onion=*/false,
                     /*network_key=*/0};

    connman.Handshake(
        /*node=*/dummyNode1,
        /*successfully_connected=*/true,
        /*remote_services=*/ServiceFlags(NODE_NETWORK | NODE_WITNESS | NODE_REDUCED_DATA),
        /*local_services=*/ServiceFlags(NODE_NETWORK | NODE_WITNESS | NODE_REDUCED_DATA),
        /*version=*/PROTOCOL_VERSION,
        /*relay_txs=*/true);

    // This test requires that we have a chain with non-zero work.
    {
        LOCK(cs_main);
        BOOST_CHECK(m_node.chainman->ActiveChain().Tip() != nullptr);
        BOOST_CHECK(m_node.chainman->ActiveChain().Tip()->nChainWork > 0);
    }

    // Test starts here
    BOOST_CHECK(peerman.SendMessages(&dummyNode1)); // should result in getheaders

    {
        LOCK(dummyNode1.cs_vSend);
        const auto& [to_send, _more, _msg_type] = dummyNode1.m_transport->GetBytesToSend(false);
        BOOST_CHECK(!to_send.empty());
    }
    connman.FlushSendBuffer(dummyNode1);

    int64_t nStartTime = GetTime();
    // Wait 21 minutes
    SetMockTime(nStartTime+21*60);
    BOOST_CHECK(peerman.SendMessages(&dummyNode1)); // should result in getheaders
    {
        LOCK(dummyNode1.cs_vSend);
        const auto& [to_send, _more, _msg_type] = dummyNode1.m_transport->GetBytesToSend(false);
        BOOST_CHECK(!to_send.empty());
    }
    // Wait 3 more minutes
    SetMockTime(nStartTime+24*60);
    BOOST_CHECK(peerman.SendMessages(&dummyNode1)); // should result in disconnect
    BOOST_CHECK(dummyNode1.fDisconnect == true);

    peerman.FinalizeNode(dummyNode1);
}

// Each variant needs a fresh node setup, so run it as two fixture test cases
// instead of a Boost data test case.
struct PurityIncompatibleOutboundSetup : RegTestingSetup {
    void Run(bool is_signet);
};

void PurityIncompatibleOutboundSetup::Run(bool is_signet)
{
    LOCK(NetEventsInterface::g_msgproc_mutex);

    ChainstateManager& chainman = *m_node.chainman;
    auto connman = std::make_unique<ConnmanTestMsg>(0x1337, 0x1337, *m_node.addrman, *m_node.netgroupman, Params());
    auto peerman = PeerManager::make(*connman, *m_node.addrman, nullptr, chainman, *m_node.mempool, *m_node.warnings, {});
    CConnman::Options connman_opts;
    connman_opts.m_max_automatic_connections = DEFAULT_MAX_PEER_CONNECTIONS;
    connman->Init(connman_opts);
    connman->SetMsgProc(peerman.get());
    Consensus::Params& consensus{const_cast<Consensus::Params&>(chainman.GetConsensus())};
    consensus.signet_blocks = is_signet;
    consensus.nAsertAnchorHeight = 1;
    consensus.nPurityActivationHeight = 6;
    consensus.nDAAHalfLife = 24 * 60 * 60;
    consensus.powLimit = uint256{"00000000ffffffffffffffffffffffffffffffffffffffffffffffffffffffff"};
    consensus.fPowAllowMinDifficultyBlocks = false;
    consensus.hashPurityActivationBlock = uint256::ONE;

    // Reuse two real proof-of-work-valid consecutive headers from the BIP110
    // branch, mapped onto small test heights to exercise the activation split.
    DataStream header_stream_636{ParseHex("1040072051a67f61dddfa3ce201b4ada733d71d247a8a0b705c7000000000000000000009b7b1a9639de9e0b51b213c4daf4874c2abc5593749ca8c6996fadca76b7549c5f65836a3d3502176e750f5f")};
    DataStream header_stream_637{ParseHex("10200a20c0b91f36e50f8c4ecf3161ceb075227b2b8b1f69a2160200000000000000000067662c5e7a746eca3516ffdbbc58f8a47f198dabbe5022eb00fc3a3e535f9664909d886a3d35021721d3547a")};
    CBlockHeader header_636;
    CBlockHeader conflicting_637;
    header_stream_636 >> header_636;
    header_stream_637 >> conflicting_637;
    BOOST_REQUIRE_EQUAL(header_636.GetHash().ToString(), "0000000000000000000216a2691f8b2b7b2275b0ce6131cf4e8c0fe5361fb9c0");
    BOOST_REQUIRE_EQUAL(conflicting_637.GetHash().ToString(), "0000000000000000000121f7aa4329b9d040bde9eac2d49b5219e57742ccbc9d");
    BOOST_REQUIRE_EQUAL(conflicting_637.hashPrevBlock, header_636.GetHash());

    {
        LOCK(cs_main);
        CBlockIndex* prev{chainman.ActiveChain().Tip()};
        for (int height = 1; height < consensus.nPurityActivationHeight - 1; ++height) {
            const uint256 hash{height == consensus.nPurityActivationHeight - 2
                                   ? header_636.hashPrevBlock
                                   : m_rng.rand256()};
            CBlockIndex* index{chainman.m_blockman.InsertBlockIndex(hash)};
            index->nHeight = height;
            index->pprev = prev;
            index->nTime = header_636.nTime -
                           (consensus.nPurityActivationHeight - 1 - height) * consensus.nPowTargetSpacing;
            index->nBits = header_636.nBits;
            index->nChainWork = prev->nChainWork + GetBlockProof(*index);
            index->RaiseValidity(BLOCK_VALID_TREE);
            index->BuildSkip();
            prev = index;
        }
    }

    auto* node = new CNode{/*id=*/0,
                           /*sock=*/nullptr,
                           CAddress(ip(0xa0b0c002), NODE_NONE),
                           /*nKeyedNetGroupIn=*/0,
                           /*nLocalHostNonceIn=*/0,
                           CAddress(),
                           /*addrNameIn=*/"",
                           ConnectionType::OUTBOUND_FULL_RELAY,
                           /*inbound_onion=*/false,
                           /*network_key=*/0};
    connman->AddTestNode(*node);
    connman->Handshake(
        *node,
        /*successfully_connected=*/true,
        /*remote_services=*/ServiceFlags(NODE_NETWORK | NODE_WITNESS | NODE_REDUCED_DATA | NODE_PURITY_ASERT),
        /*local_services=*/ServiceFlags(NODE_NETWORK | NODE_WITNESS | NODE_REDUCED_DATA),
        /*version=*/PROTOCOL_VERSION,
        /*relay_txs=*/true);
    BOOST_REQUIRE(!node->m_is_non_bip110_outbound);
    BOOST_REQUIRE_EQUAL(connman->GetBIP110FullOutboundConnCount(), 1);

    const std::atomic<bool> interrupt{false};
    std::vector<CBlock> shared_headers{CBlock{header_636}};
    DataStream shared_headers_stream;
    shared_headers_stream << TX_WITH_WITNESS(shared_headers);
    peerman->ProcessMessage(*node, NetMsgType::HEADERS, shared_headers_stream, /*time_received=*/0us, interrupt);

    CNodeStateStats stats;
    BOOST_REQUIRE(peerman->GetNodeStateStats(node->GetId(), stats));
    BOOST_REQUIRE_EQUAL(stats.nSyncHeight, consensus.nPurityActivationHeight - 1);
    BOOST_REQUIRE_EQUAL(stats.m_chain_sync_protected, !is_signet);

    std::vector<CBlock> conflicting_headers{CBlock{conflicting_637}};
    DataStream conflicting_headers_stream;
    conflicting_headers_stream << TX_WITH_WITNESS(conflicting_headers);
    peerman->ProcessMessage(*node, NetMsgType::HEADERS, conflicting_headers_stream, /*time_received=*/0us, interrupt);

    BOOST_REQUIRE(peerman->GetNodeStateStats(node->GetId(), stats));
    BOOST_CHECK_EQUAL(stats.nSyncHeight, consensus.nPurityActivationHeight - 1);
    BOOST_CHECK(!stats.m_chain_sync_protected);
    BOOST_CHECK(node->m_is_non_bip110_outbound);
    BOOST_CHECK(!node->CountsTowardOutboundTarget());
    BOOST_CHECK_EQUAL(connman->GetBIP110FullOutboundConnCount(), 0);
    BOOST_CHECK(!node->fDisconnect);

    peerman->FinalizeNode(*node);
    connman->ClearTestNodes();
}

BOOST_FIXTURE_TEST_CASE(purity_incompatible_outbound_is_demoted, PurityIncompatibleOutboundSetup)
{
    Run(/*is_signet=*/false);
}

BOOST_FIXTURE_TEST_CASE(purity_incompatible_outbound_is_demoted_signet, PurityIncompatibleOutboundSetup)
{
    Run(/*is_signet=*/true);
}

BOOST_FIXTURE_TEST_CASE(purity_stale_outbound_not_connected_after_prefix, RegTestingSetup)
{
    LOCK(NetEventsInterface::g_msgproc_mutex);

    ChainstateManager& chainman = *m_node.chainman;
    auto connman = std::make_unique<ConnmanTestMsg>(0x1337, 0x1337, *m_node.addrman, *m_node.netgroupman, Params());
    auto peerman = PeerManager::make(*connman, *m_node.addrman, nullptr, chainman, *m_node.mempool, *m_node.warnings, {});
    CConnman::Options connman_opts;
    connman_opts.m_max_automatic_connections = DEFAULT_MAX_PEER_CONNECTIONS;
    connman->Init(connman_opts);
    connman->SetMsgProc(peerman.get());
    Consensus::Params& consensus{const_cast<Consensus::Params&>(chainman.GetConsensus())};
    consensus.nPurityActivationHeight = 6;
    peerman->SetBestBlock(consensus.nPurityActivationHeight - 1, 0s);

    auto* node = new CNode{/*id=*/0,
                           /*sock=*/nullptr,
                           CAddress(ip(0xa0b0c002), NODE_NONE),
                           /*nKeyedNetGroupIn=*/0,
                           /*nLocalHostNonceIn=*/0,
                           CAddress(),
                           /*addrNameIn=*/"",
                           ConnectionType::OUTBOUND_FULL_RELAY,
                           /*inbound_onion=*/false,
                           /*network_key=*/0};
    connman->AddTestNode(*node);
    connman->Handshake(
        *node,
        /*successfully_connected=*/true,
        /*remote_services=*/ServiceFlags(NODE_NETWORK | NODE_WITNESS),
        /*local_services=*/ServiceFlags(NODE_NETWORK | NODE_WITNESS | NODE_REDUCED_DATA),
        /*version=*/PROTOCOL_VERSION,
        /*relay_txs=*/true);
    BOOST_CHECK(node->fDisconnect);
    BOOST_CHECK(!node->m_is_non_bip110_outbound);

    peerman->FinalizeNode(*node);
    connman->ClearTestNodes();
}

BOOST_FIXTURE_TEST_CASE(signet_unverified_outbound_has_bounded_lifetime, RegTestingSetup)
{
    LOCK(NetEventsInterface::g_msgproc_mutex);
    auto& chainman = *m_node.chainman;
    auto connman = std::make_unique<ConnmanTestMsg>(0x1337, 0x1337, *m_node.addrman, *m_node.netgroupman, Params());
    auto peerman = PeerManager::make(*connman, *m_node.addrman, nullptr, chainman, *m_node.mempool, *m_node.warnings, {});
    CConnman::Options options;
    options.m_max_automatic_connections = DEFAULT_MAX_PEER_CONNECTIONS;
    connman->Init(options);
    connman->SetMsgProc(peerman.get());
    auto& consensus = const_cast<Consensus::Params&>(chainman.GetConsensus());
    consensus.signet_blocks = true;
    consensus.nPurityActivationHeight = 6;
    peerman->SetBestBlock(5, 0s);
    const auto start = GetTime<std::chrono::seconds>();
    auto* node = new CNode{0, nullptr, CAddress(ip(0xa0b0c003), NODE_NONE), 0, 0, CAddress(), "",
                           ConnectionType::OUTBOUND_FULL_RELAY, false, 0};
    connman->AddTestNode(*node);
    const auto services = ServiceFlags(NODE_NETWORK | NODE_WITNESS | NODE_REDUCED_DATA | NODE_PURITY_ASERT);
    connman->Handshake(*node, true, services, services, PROTOCOL_VERSION, true);
    BOOST_CHECK(!node->fDisconnect);
    BOOST_CHECK(!node->m_has_all_wanted_services);
    BOOST_CHECK(!node->m_signet_chain_verified);
    BOOST_CHECK(peerman->SendMessages(node));
    SetMockTime(start + 21min);
    BOOST_CHECK(peerman->SendMessages(node));
    BOOST_CHECK(node->fDisconnect);
    peerman->FinalizeNode(*node);
    connman->ClearTestNodes();
}

// A limited peer disconnects when asked for a block beyond what it has to keep. The Signet chain
// check asks it for the most recent block of its chain that we have validated, if that block is
// within its range, and not after a full headers message.
BOOST_FIXTURE_TEST_CASE(signet_chain_check_within_limited_peer_range, TestChain100Setup)
{
    LOCK(NetEventsInterface::g_msgproc_mutex);
    auto& chainman = *m_node.chainman;
    // Our node has validated 100 blocks and has the headers of 400 more.
    std::vector<CBlockHeader> more_headers;
    CBlockHeader header{WITH_LOCK(cs_main, return chainman.ActiveChain().Tip()->GetBlockHeader())};
    for (int i{0}; i < 400; ++i) {
        header.hashPrevBlock = header.GetHash();
        ++header.nTime;
        while (!CheckProofOfWork(header.GetHash(), header.nBits, chainman.GetConsensus())) ++header.nNonce;
        more_headers.push_back(header);
    }
    BlockValidationState state;
    BOOST_REQUIRE(chainman.ProcessNewBlockHeaders(more_headers, /*min_pow_checked=*/true, state));

    auto connman = std::make_unique<ConnmanTestMsg>(0x1337, 0x1337, *m_node.addrman, *m_node.netgroupman, Params());
    PeerManager::Options opts;
    opts.max_headers_result = 10;
    auto peerman = PeerManager::make(*connman, *m_node.addrman, nullptr, chainman, *m_node.mempool, *m_node.warnings, opts);
    connman->SetMsgProc(peerman.get());
    auto& consensus = const_cast<Consensus::Params&>(chainman.GetConsensus());
    consensus.signet_blocks = true;
    consensus.nPurityActivationHeight = 6;

    const auto index_at{[&](int height) { return WITH_LOCK(cs_main, return chainman.m_best_header->GetAncestor(height)); }};
    // Send the peer's headers of these heights and return the blocks our node then asks it for.
    const auto requested_after_headers{[&](CNode& peer, int first, int last) EXCLUSIVE_LOCKS_REQUIRED(NetEventsInterface::g_msgproc_mutex) {
        std::vector<CBlock> headers;
        for (int height{first}; height <= last; ++height) headers.emplace_back(index_at(height)->GetBlockHeader());
        connman->FlushSendBuffer(peer); // The transport is shared with the fake peer.
        BOOST_REQUIRE(connman->ReceiveMsgFrom(peer, NetMsg::Make(NetMsgType::HEADERS, TX_WITH_WITNESS(headers))));
        // The transport takes the first message of an empty queue. Fill it, so that vSendMsg gets all that follow.
        connman->PushMessage(&peer, NetMsg::Make(NetMsgType::PING, uint64_t{0}));
        peer.fPauseSend = false;
        connman->ProcessMessagesOnce(peer);
        std::vector<uint256> requested;
        LOCK(peer.cs_vSend);
        for (const auto& msg : peer.vSendMsg) {
            if (msg.m_type != NetMsgType::GETDATA) continue;
            std::vector<CInv> invs;
            SpanReader{msg.data} >> invs;
            for (const auto& inv : invs) requested.push_back(inv.hash);
        }
        return requested;
    }};

    const ServiceFlags purity{NODE_WITNESS | NODE_REDUCED_DATA | NODE_PURITY_ASERT};
    CNode ahead{0, nullptr, CAddress(ip(0xa0b0c001), NODE_NONE), 0, 0, CAddress(), "", ConnectionType::INBOUND, false, 0};
    CNode level{1, nullptr, CAddress(ip(0xa0b0c002), NODE_NONE), 1, 0, CAddress(), "", ConnectionType::INBOUND, false, 1};
    CNode full{2, nullptr, CAddress(ip(0xa0b0c003), NODE_NONE), 2, 0, CAddress(), "", ConnectionType::INBOUND, false, 2};
    connman->Handshake(ahead, true, ServiceFlags(NODE_NETWORK_LIMITED | purity), purity, PROTOCOL_VERSION, true);
    connman->Handshake(level, true, ServiceFlags(NODE_NETWORK_LIMITED | purity), purity, PROTOCOL_VERSION, true);
    connman->Handshake(full, true, ServiceFlags(NODE_NETWORK | purity), purity, PROTOCOL_VERSION, true);

    // A full message: the limited peer may have more headers, so its range is not known.
    BOOST_CHECK(requested_after_headers(ahead, 1, 10).empty());
    // Our last validated block, 100, is beyond the range of a limited peer at 386.
    BOOST_CHECK(requested_after_headers(ahead, 385, 386).empty());
    // It is within the range of one at 385.
    BOOST_CHECK(requested_after_headers(ahead, 384, 385) == std::vector{index_at(100)->GetBlockHash()});
    // A limited peer at our tip is asked for that block, not for the oldest one in its range.
    BOOST_CHECK(requested_after_headers(level, 99, 100) == std::vector{index_at(100)->GetBlockHash()});
    // A peer that keeps all blocks is asked for the activation block at once.
    BOOST_CHECK(requested_after_headers(full, 1, 10) == std::vector{index_at(6)->GetBlockHash()});

    peerman->FinalizeNode(ahead);
    peerman->FinalizeNode(level);
    peerman->FinalizeNode(full);
}

BOOST_FIXTURE_TEST_CASE(purity_incompatible_outbound_disconnected_after_prefix, RegTestingSetup)
{
    LOCK(NetEventsInterface::g_msgproc_mutex);

    ChainstateManager& chainman = *m_node.chainman;
    auto connman = std::make_unique<ConnmanTestMsg>(0x1337, 0x1337, *m_node.addrman, *m_node.netgroupman, Params());
    auto peerman = PeerManager::make(*connman, *m_node.addrman, nullptr, chainman, *m_node.mempool, *m_node.warnings, {});
    CConnman::Options connman_opts;
    connman_opts.m_max_automatic_connections = DEFAULT_MAX_PEER_CONNECTIONS;
    connman->Init(connman_opts);
    connman->SetMsgProc(peerman.get());
    Consensus::Params& consensus{const_cast<Consensus::Params&>(chainman.GetConsensus())};
    consensus.nAsertAnchorHeight = 1;
    consensus.nPurityActivationHeight = 6;
    consensus.nDAAHalfLife = 24 * 60 * 60;
    consensus.powLimit = uint256{"00000000ffffffffffffffffffffffffffffffffffffffffffffffffffffffff"};
    consensus.fPowAllowMinDifficultyBlocks = false;
    consensus.hashPurityActivationBlock = uint256::ONE;

    DataStream header_stream_636{ParseHex("1040072051a67f61dddfa3ce201b4ada733d71d247a8a0b705c7000000000000000000009b7b1a9639de9e0b51b213c4daf4874c2abc5593749ca8c6996fadca76b7549c5f65836a3d3502176e750f5f")};
    DataStream header_stream_637{ParseHex("10200a20c0b91f36e50f8c4ecf3161ceb075227b2b8b1f69a2160200000000000000000067662c5e7a746eca3516ffdbbc58f8a47f198dabbe5022eb00fc3a3e535f9664909d886a3d35021721d3547a")};
    CBlockHeader header_636;
    CBlockHeader conflicting_637;
    header_stream_636 >> header_636;
    header_stream_637 >> conflicting_637;

    {
        LOCK(cs_main);
        CBlockIndex* prev{chainman.ActiveChain().Tip()};
        for (int height = 1; height < consensus.nPurityActivationHeight - 1; ++height) {
            const uint256 hash{height == consensus.nPurityActivationHeight - 2
                                   ? header_636.hashPrevBlock
                                   : m_rng.rand256()};
            CBlockIndex* index{chainman.m_blockman.InsertBlockIndex(hash)};
            index->nHeight = height;
            index->pprev = prev;
            index->nTime = header_636.nTime -
                           (consensus.nPurityActivationHeight - 1 - height) * consensus.nPowTargetSpacing;
            index->nBits = header_636.nBits;
            index->nChainWork = prev->nChainWork + GetBlockProof(*index);
            index->RaiseValidity(BLOCK_VALID_TREE);
            index->BuildSkip();
            prev = index;
        }
    }

    auto* node = new CNode{/*id=*/0,
                           /*sock=*/nullptr,
                           CAddress(ip(0xa0b0c002), NODE_NONE),
                           /*nKeyedNetGroupIn=*/0,
                           /*nLocalHostNonceIn=*/0,
                           CAddress(),
                           /*addrNameIn=*/"",
                           ConnectionType::OUTBOUND_FULL_RELAY,
                           /*inbound_onion=*/false,
                           /*network_key=*/0};
    connman->AddTestNode(*node);
    connman->Handshake(
        *node,
        /*successfully_connected=*/true,
        /*remote_services=*/ServiceFlags(NODE_NETWORK | NODE_WITNESS | NODE_REDUCED_DATA | NODE_PURITY_ASERT),
        /*local_services=*/ServiceFlags(NODE_NETWORK | NODE_WITNESS | NODE_REDUCED_DATA),
        /*version=*/PROTOCOL_VERSION,
        /*relay_txs=*/true);
    BOOST_REQUIRE(!node->m_is_non_bip110_outbound);

    const std::atomic<bool> interrupt{false};
    std::vector<CBlock> shared_headers{CBlock{header_636}};
    DataStream shared_headers_stream;
    shared_headers_stream << TX_WITH_WITNESS(shared_headers);
    peerman->ProcessMessage(*node, NetMsgType::HEADERS, shared_headers_stream, /*time_received=*/0us, interrupt);

    peerman->SetBestBlock(consensus.nPurityActivationHeight - 1, 0s);

    std::vector<CBlock> conflicting_headers{CBlock{conflicting_637}};
    DataStream conflicting_headers_stream;
    conflicting_headers_stream << TX_WITH_WITNESS(conflicting_headers);
    peerman->ProcessMessage(*node, NetMsgType::HEADERS, conflicting_headers_stream, /*time_received=*/0us, interrupt);

    BOOST_CHECK(node->fDisconnect);
    BOOST_CHECK(!node->m_is_non_bip110_outbound);
    BOOST_CHECK(node->CountsTowardOutboundTarget());

    peerman->FinalizeNode(*node);
    connman->ClearTestNodes();
}

BOOST_FIXTURE_TEST_CASE(purity_existing_stale_outbound_dropped_after_prefix, RegTestingSetup)
{
    LOCK(NetEventsInterface::g_msgproc_mutex);

    ChainstateManager& chainman = *m_node.chainman;
    auto connman = std::make_unique<ConnmanTestMsg>(0x1337, 0x1337, *m_node.addrman, *m_node.netgroupman, Params());
    auto peerman = PeerManager::make(*connman, *m_node.addrman, nullptr, chainman, *m_node.mempool, *m_node.warnings, {});
    CConnman::Options connman_opts;
    connman_opts.m_max_automatic_connections = DEFAULT_MAX_PEER_CONNECTIONS;
    connman->Init(connman_opts);
    connman->SetMsgProc(peerman.get());
    Consensus::Params& consensus{const_cast<Consensus::Params&>(chainman.GetConsensus())};
    consensus.nPurityActivationHeight = 6;

    auto* node = new CNode{/*id=*/0,
                           /*sock=*/nullptr,
                           CAddress(ip(0xa0b0c002), NODE_NONE),
                           /*nKeyedNetGroupIn=*/0,
                           /*nLocalHostNonceIn=*/0,
                           CAddress(),
                           /*addrNameIn=*/"",
                           ConnectionType::OUTBOUND_FULL_RELAY,
                           /*inbound_onion=*/false,
                           /*network_key=*/0};
    connman->AddTestNode(*node);
    connman->Handshake(
        *node,
        /*successfully_connected=*/true,
        /*remote_services=*/ServiceFlags(NODE_NETWORK | NODE_WITNESS),
        /*local_services=*/ServiceFlags(NODE_NETWORK | NODE_WITNESS | NODE_REDUCED_DATA),
        /*version=*/PROTOCOL_VERSION,
        /*relay_txs=*/true);
    BOOST_REQUIRE(node->m_is_non_bip110_outbound);
    BOOST_REQUIRE(!node->fDisconnect);

    peerman->SetBestBlock(consensus.nPurityActivationHeight - 1, 0s);
    BOOST_CHECK(peerman->SendMessages(node));
    BOOST_CHECK(node->fDisconnect);

    peerman->FinalizeNode(*node);
    connman->ClearTestNodes();
}

struct OutboundTest : TestingSetup {
void AddRandomOutboundPeer(NodeId& id, std::vector<CNode*>& vNodes, PeerManager& peerLogic, ConnmanTestMsg& connman, ConnectionType connType, bool onion_peer = false)
{
    CAddress addr;

    if (onion_peer) {
        auto tor_addr{m_rng.randbytes(ADDR_TORV3_SIZE)};
        BOOST_REQUIRE(addr.SetSpecial(OnionToString(tor_addr)));
    }

    while (!addr.IsRoutable()) {
        addr = CAddress(ip(m_rng.randbits(32)), NODE_NONE);
    }

    vNodes.emplace_back(new CNode{id++,
                                  /*sock=*/nullptr,
                                  addr,
                                  /*nKeyedNetGroupIn=*/0,
                                  /*nLocalHostNonceIn=*/0,
                                  CAddress(),
                                  /*addrNameIn=*/"",
                                  connType,
                                  /*inbound_onion=*/false,
                                  /*network_key=*/0});
    CNode &node = *vNodes.back();
    node.SetCommonVersion(PROTOCOL_VERSION);

    peerLogic.InitializeNode(node, ServiceFlags(NODE_NETWORK | NODE_WITNESS));
    node.fSuccessfullyConnected = true;

    connman.AddTestNode(node);
}
}; // struct OutboundTest

BOOST_FIXTURE_TEST_CASE(stale_tip_peer_management, OutboundTest)
{
    NodeId id{0};
    auto connman = std::make_unique<ConnmanTestMsg>(0x1337, 0x1337, *m_node.addrman, *m_node.netgroupman, Params());
    auto peerLogic = PeerManager::make(*connman, *m_node.addrman, nullptr, *m_node.chainman, *m_node.mempool, *m_node.warnings, {});

    constexpr int max_outbound_full_relay = MAX_OUTBOUND_FULL_RELAY_CONNECTIONS;
    CConnman::Options options;
    options.m_max_automatic_connections = DEFAULT_MAX_PEER_CONNECTIONS;

    const auto time_init{GetTime<std::chrono::seconds>()};
    SetMockTime(time_init);
    const auto time_later{time_init + 3 * std::chrono::seconds{m_node.chainman->GetConsensus().nPowTargetSpacing} + 1s};
    connman->Init(options);
    std::vector<CNode *> vNodes;

    // Mock some outbound peers
    for (int i = 0; i < max_outbound_full_relay; ++i) {
        AddRandomOutboundPeer(id, vNodes, *peerLogic, *connman, ConnectionType::OUTBOUND_FULL_RELAY);
    }

    peerLogic->CheckForStaleTipAndEvictPeers();

    // No nodes should be marked for disconnection while we have no extra peers
    for (const CNode *node : vNodes) {
        BOOST_CHECK(node->fDisconnect == false);
    }

    SetMockTime(time_later);

    // Now tip should definitely be stale, and we should look for an extra
    // outbound peer
    peerLogic->CheckForStaleTipAndEvictPeers();
    BOOST_CHECK(connman->GetTryNewOutboundPeer());

    // Still no peers should be marked for disconnection
    for (const CNode *node : vNodes) {
        BOOST_CHECK(node->fDisconnect == false);
    }

    // If we add one more peer, something should get marked for eviction
    // on the next check (since we're mocking the time to be in the future, the
    // required time connected check should be satisfied).
    SetMockTime(time_init);
    AddRandomOutboundPeer(id, vNodes, *peerLogic, *connman, ConnectionType::OUTBOUND_FULL_RELAY);
    SetMockTime(time_later);

    peerLogic->CheckForStaleTipAndEvictPeers();
    for (int i = 0; i < max_outbound_full_relay; ++i) {
        BOOST_CHECK(vNodes[i]->fDisconnect == false);
    }
    // Last added node should get marked for eviction
    BOOST_CHECK(vNodes.back()->fDisconnect == true);

    vNodes.back()->fDisconnect = false;

    // Update the last announced block time for the last
    // peer, and check that the next newest node gets evicted.
    peerLogic->UpdateLastBlockAnnounceTime(vNodes.back()->GetId(), GetTime());

    peerLogic->CheckForStaleTipAndEvictPeers();
    for (int i = 0; i < max_outbound_full_relay - 1; ++i) {
        BOOST_CHECK(vNodes[i]->fDisconnect == false);
    }
    BOOST_CHECK(vNodes[max_outbound_full_relay-1]->fDisconnect == true);
    BOOST_CHECK(vNodes.back()->fDisconnect == false);

    vNodes[max_outbound_full_relay - 1]->fDisconnect = false;

    // Add an onion peer, that will be protected because it is the only one for
    // its network, so another peer gets disconnected instead.
    SetMockTime(time_init);
    AddRandomOutboundPeer(id, vNodes, *peerLogic, *connman, ConnectionType::OUTBOUND_FULL_RELAY, /*onion_peer=*/true);
    SetMockTime(time_later);
    peerLogic->CheckForStaleTipAndEvictPeers();

    for (int i = 0; i < max_outbound_full_relay - 2; ++i) {
        BOOST_CHECK(vNodes[i]->fDisconnect == false);
    }
    BOOST_CHECK(vNodes[max_outbound_full_relay - 2]->fDisconnect == false);
    BOOST_CHECK(vNodes[max_outbound_full_relay - 1]->fDisconnect == true);
    BOOST_CHECK(vNodes[max_outbound_full_relay]->fDisconnect == false);

    // Add a second onion peer which won't be protected
    SetMockTime(time_init);
    AddRandomOutboundPeer(id, vNodes, *peerLogic, *connman, ConnectionType::OUTBOUND_FULL_RELAY, /*onion_peer=*/true);
    SetMockTime(time_later);
    peerLogic->CheckForStaleTipAndEvictPeers();

    BOOST_CHECK(vNodes.back()->fDisconnect == true);

    for (const CNode *node : vNodes) {
        peerLogic->FinalizeNode(*node);
    }

    connman->ClearTestNodes();
}

BOOST_FIXTURE_TEST_CASE(block_relay_only_eviction, OutboundTest)
{
    NodeId id{0};
    auto connman = std::make_unique<ConnmanTestMsg>(0x1337, 0x1337, *m_node.addrman, *m_node.netgroupman, Params());
    auto peerLogic = PeerManager::make(*connman, *m_node.addrman, nullptr, *m_node.chainman, *m_node.mempool, *m_node.warnings, {});

    constexpr int max_outbound_block_relay{MAX_BLOCK_RELAY_ONLY_CONNECTIONS};
    constexpr int64_t MINIMUM_CONNECT_TIME{30};
    CConnman::Options options;
    options.m_max_automatic_connections = DEFAULT_MAX_PEER_CONNECTIONS;

    connman->Init(options);
    std::vector<CNode*> vNodes;

    // Add block-relay-only peers up to the limit
    for (int i = 0; i < max_outbound_block_relay; ++i) {
        AddRandomOutboundPeer(id, vNodes, *peerLogic, *connman, ConnectionType::BLOCK_RELAY);
    }
    peerLogic->CheckForStaleTipAndEvictPeers();

    for (int i = 0; i < max_outbound_block_relay; ++i) {
        BOOST_CHECK(vNodes[i]->fDisconnect == false);
    }

    // Add an extra block-relay-only peer breaking the limit (mocks logic in ThreadOpenConnections)
    AddRandomOutboundPeer(id, vNodes, *peerLogic, *connman, ConnectionType::BLOCK_RELAY);
    peerLogic->CheckForStaleTipAndEvictPeers();

    // The extra peer should only get marked for eviction after MINIMUM_CONNECT_TIME
    for (int i = 0; i < max_outbound_block_relay; ++i) {
        BOOST_CHECK(vNodes[i]->fDisconnect == false);
    }
    BOOST_CHECK(vNodes.back()->fDisconnect == false);

    SetMockTime(GetTime() + MINIMUM_CONNECT_TIME + 1);
    peerLogic->CheckForStaleTipAndEvictPeers();
    for (int i = 0; i < max_outbound_block_relay; ++i) {
        BOOST_CHECK(vNodes[i]->fDisconnect == false);
    }
    BOOST_CHECK(vNodes.back()->fDisconnect == true);

    // Update the last block time for the extra peer,
    // and check that the next youngest peer gets evicted.
    vNodes.back()->fDisconnect = false;
    vNodes.back()->m_last_block_time = GetTime<std::chrono::seconds>();

    peerLogic->CheckForStaleTipAndEvictPeers();
    for (int i = 0; i < max_outbound_block_relay - 1; ++i) {
        BOOST_CHECK(vNodes[i]->fDisconnect == false);
    }
    BOOST_CHECK(vNodes[max_outbound_block_relay - 1]->fDisconnect == true);
    BOOST_CHECK(vNodes.back()->fDisconnect == false);

    for (const CNode* node : vNodes) {
        peerLogic->FinalizeNode(*node);
    }
    connman->ClearTestNodes();
}

//! BIP-110: peers that don't advertise NODE_REDUCED_DATA are tolerated as
//! *additional* connections, so they must never count towards the automatic
//! outbound targets. Otherwise ThreadOpenConnections opens replacements for them
//! (it skips them) while the eviction logic disconnects good peers to compensate
//! (it used to count them), churning the outbound peer set.
BOOST_FIXTURE_TEST_CASE(stale_outbound_peers_are_additional, OutboundTest)
{
    NodeId id{0};
    auto connman = std::make_unique<ConnmanTestMsg>(0x1337, 0x1337, *m_node.addrman, *m_node.netgroupman, Params());
    auto peerLogic = PeerManager::make(*connman, *m_node.addrman, nullptr, *m_node.chainman, *m_node.mempool, *m_node.warnings, {});

    CConnman::Options options;
    options.m_max_automatic_connections = DEFAULT_MAX_PEER_CONNECTIONS;
    connman->Init(options);

    const auto time_init{GetTime<std::chrono::seconds>()};
    SetMockTime(time_init);
    std::vector<CNode*> vNodes;

    // This test exercises target/eviction accounting, not the -maxstaleoutbound
    // limit, so demote with a generous budget that never trips it.
    auto demote = [&](CNode& n) { return connman->DemoteToStaleOutbound(n, 1000); };

    // A stale peer is only tolerated while its outbound target still has room, so
    // they arrive first here, as during a rollout where BIP110 peers are scarce.
    const size_t first_stale{vNodes.size()};
    const int kStaleFullRelay{3};
    for (int i = 0; i < kStaleFullRelay; ++i) {
        AddRandomOutboundPeer(id, vNodes, *peerLogic, *connman, ConnectionType::OUTBOUND_FULL_RELAY);
        BOOST_CHECK(demote(*vNodes.back()));
    }
    AddRandomOutboundPeer(id, vNodes, *peerLogic, *connman, ConnectionType::BLOCK_RELAY);
    BOOST_CHECK(demote(*vNodes.back()));
    // None of them count towards the targets they are filling in for.
    BOOST_CHECK_EQUAL(connman->GetBIP110FullOutboundConnCount(), 0);
    BOOST_CHECK_EQUAL(connman->GetExtraFullOutboundCount(), 0);
    BOOST_CHECK_EQUAL(connman->GetExtraBlockRelayCount(), 0);

    // BIP110 peers then arrive and fill both targets. They are not gated, so the
    // stale peers we already tolerate end up on top of a full target.
    const size_t first_good{vNodes.size()};
    for (int i = 0; i < MAX_OUTBOUND_FULL_RELAY_CONNECTIONS; ++i) {
        AddRandomOutboundPeer(id, vNodes, *peerLogic, *connman, ConnectionType::OUTBOUND_FULL_RELAY);
    }
    for (int i = 0; i < MAX_BLOCK_RELAY_ONLY_CONNECTIONS; ++i) {
        AddRandomOutboundPeer(id, vNodes, *peerLogic, *connman, ConnectionType::BLOCK_RELAY);
    }
    BOOST_CHECK_EQUAL(connman->GetBIP110FullOutboundConnCount(), MAX_OUTBOUND_FULL_RELAY_CONNECTIONS);
    BOOST_CHECK_EQUAL(connman->GetExtraFullOutboundCount(), 0);
    BOOST_CHECK_EQUAL(connman->GetExtraBlockRelayCount(), 0);

    // With the target now full, a further stale peer buys us nothing: it is
    // refused and the caller disconnects it rather than growing the peer set.
    AddRandomOutboundPeer(id, vNodes, *peerLogic, *connman, ConnectionType::OUTBOUND_FULL_RELAY);
    BOOST_CHECK(!demote(*vNodes.back()));
    BOOST_CHECK(vNodes.back()->CountsTowardOutboundTarget()); // not demoted
    BOOST_CHECK(vNodes.back()->fDisconnect);
    vNodes.back()->fDisconnect = false; // keep it out of the way below
    vNodes.pop_back();

    // ...and nothing gets evicted to make room for the ones we do tolerate.
    SetMockTime(time_init + 3 * std::chrono::seconds{m_node.chainman->GetConsensus().nPowTargetSpacing} + 1s);
    peerLogic->CheckForStaleTipAndEvictPeers();
    for (const CNode* node : vNodes) {
        BOOST_CHECK(node->fDisconnect == false);
    }

    // A tolerated stale peer must not mask a genuinely extra good peer. Give the
    // BIP110 peers filling the target a recent block announcement so they are not
    // the natural eviction candidates, and leave the extra peer worse than them
    // but still better than a stale peer, which has never announced at all. If
    // the full-relay candidate scan failed to skip stale peers it would pick one
    // of those instead, culling a peer we deliberately chose to tolerate.
    for (size_t i = first_good; i < vNodes.size(); ++i) {
        peerLogic->UpdateLastBlockAnnounceTime(vNodes[i]->GetId(), GetTime());
        vNodes[i]->m_last_block_time = GetTime<std::chrono::seconds>();
    }
    SetMockTime(time_init);
    AddRandomOutboundPeer(id, vNodes, *peerLogic, *connman, ConnectionType::OUTBOUND_FULL_RELAY);
    CNode& extra_full_relay{*vNodes.back()};
    peerLogic->UpdateLastBlockAnnounceTime(extra_full_relay.GetId(), GetTime() - 1000);
    AddRandomOutboundPeer(id, vNodes, *peerLogic, *connman, ConnectionType::BLOCK_RELAY);
    CNode& extra_block_relay{*vNodes.back()};
    // The stale peers are still ignored, so exactly one of each type is extra.
    BOOST_CHECK_EQUAL(connman->GetExtraFullOutboundCount(), 1);
    BOOST_CHECK_EQUAL(connman->GetExtraBlockRelayCount(), 1);

    SetMockTime(time_init + 3 * std::chrono::seconds{m_node.chainman->GetConsensus().nPowTargetSpacing} + 1s);
    peerLogic->CheckForStaleTipAndEvictPeers();
    BOOST_CHECK(extra_full_relay.fDisconnect == true);
    BOOST_CHECK(extra_block_relay.fDisconnect == true);
    for (size_t i = first_stale; i < first_good; ++i) {
        BOOST_CHECK(vNodes[i]->m_is_non_bip110_outbound);
        BOOST_CHECK(vNodes[i]->fDisconnect == false);
    }
    for (size_t i = first_good; i < vNodes.size() - 2; ++i) {
        BOOST_CHECK(vNodes[i]->fDisconnect == false);
    }
    extra_full_relay.fDisconnect = false;
    extra_block_relay.fDisconnect = false;

    // Dropping the stale peers must not underflow the counts.
    for (size_t i = first_stale; i < first_good; ++i) {
        vNodes[i]->fDisconnect = true;
    }
    BOOST_CHECK_EQUAL(connman->GetExtraFullOutboundCount(), 1);
    BOOST_CHECK_EQUAL(connman->GetExtraBlockRelayCount(), 1);

    for (const CNode* node : vNodes) {
        peerLogic->FinalizeNode(*node);
    }
    connman->ClearTestNodes();
}

//! BIP-110: a stale peer is not our outbound coverage of its network either, so
//! it cannot strip the "only peer on this network" eviction protection from a
//! BIP110 peer sharing that network.
BOOST_FIXTURE_TEST_CASE(stale_outbound_is_not_network_coverage, OutboundTest)
{
    NodeId id{0};
    auto connman = std::make_unique<ConnmanTestMsg>(0x1337, 0x1337, *m_node.addrman, *m_node.netgroupman, Params());
    auto peerLogic = PeerManager::make(*connman, *m_node.addrman, nullptr, *m_node.chainman, *m_node.mempool, *m_node.warnings, {});

    CConnman::Options options;
    options.m_max_automatic_connections = DEFAULT_MAX_PEER_CONNECTIONS;
    connman->Init(options);
    std::vector<CNode*> vNodes;

    AddRandomOutboundPeer(id, vNodes, *peerLogic, *connman, ConnectionType::OUTBOUND_FULL_RELAY, /*onion_peer=*/true);
    AddRandomOutboundPeer(id, vNodes, *peerLogic, *connman, ConnectionType::OUTBOUND_FULL_RELAY, /*onion_peer=*/true);
    BOOST_CHECK(connman->MultipleManualOrFullOutboundConnsLocked(NET_ONION));
    BOOST_CHECK(connman->DemoteToStaleOutbound(*vNodes.back(), /*max_stale=*/1000));
    BOOST_CHECK(!connman->MultipleManualOrFullOutboundConnsLocked(NET_ONION));

    for (const CNode* node : vNodes) {
        peerLogic->FinalizeNode(*node);
    }
    connman->ClearTestNodes();
}

//! BIP-110: a demoted stale outbound peer draws on the inbound budget. It is
//! refused (so the caller disconnects it) when either -maxstaleoutbound are
//! already tolerated or the inbound budget is full; the latter keeps a later
//! outbound connection from pushing us past -maxconnections.
BOOST_FIXTURE_TEST_CASE(stale_outbound_respects_maxconnections, OutboundTest)
{
    NodeId id{0};
    auto connman = std::make_unique<ConnmanTestMsg>(0x1337, 0x1337, *m_node.addrman, *m_node.netgroupman, Params());
    auto peerLogic = PeerManager::make(*connman, *m_node.addrman, nullptr, *m_node.chainman, *m_node.mempool, *m_node.warnings, {});

    CConnman::Options options;
    options.m_max_automatic_connections = 20;
    connman->Init(options);
    std::vector<CNode*> vNodes;

    // The inbound budget is -maxconnections minus the reserved outbound slots.
    const int max_inbound = options.m_max_automatic_connections
        - (MAX_OUTBOUND_FULL_RELAY_CONNECTIONS + MAX_BLOCK_RELAY_ONLY_CONNECTIONS + MAX_FEELER_CONNECTIONS);
    BOOST_REQUIRE(max_inbound > 1);

    // -maxstaleoutbound caps how many we tolerate, independent of inbound room.
    AddRandomOutboundPeer(id, vNodes, *peerLogic, *connman, ConnectionType::OUTBOUND_FULL_RELAY);
    BOOST_CHECK(connman->DemoteToStaleOutbound(*vNodes.back(), /*max_stale=*/1));
    BOOST_CHECK(!vNodes.back()->CountsTowardOutboundTarget());
    AddRandomOutboundPeer(id, vNodes, *peerLogic, *connman, ConnectionType::OUTBOUND_FULL_RELAY);
    BOOST_CHECK(!connman->DemoteToStaleOutbound(*vNodes.back(), /*max_stale=*/1)); // at limit
    BOOST_CHECK(vNodes.back()->CountsTowardOutboundTarget()); // not demoted

    // Fill the inbound budget: the one demoted stale peer already occupies a slot.
    for (int i = 1; i < max_inbound; ++i) {
        AddRandomOutboundPeer(id, vNodes, *peerLogic, *connman, ConnectionType::INBOUND);
    }

    // With the inbound budget full, a further stale outbound peer has no room: it
    // is refused (rather than evicting an inbound peer) and keeps counting as
    // outbound. The -maxstaleoutbound limit is generous here, so this is the
    // inbound-room path, not the limit path.
    AddRandomOutboundPeer(id, vNodes, *peerLogic, *connman, ConnectionType::OUTBOUND_FULL_RELAY);
    BOOST_CHECK(!connman->DemoteToStaleOutbound(*vNodes.back(), /*max_stale=*/1000));
    BOOST_CHECK(vNodes.back()->CountsTowardOutboundTarget()); // not demoted
    BOOST_CHECK(std::none_of(vNodes.begin(), vNodes.end(), [](const CNode* n) {
        return n->IsInboundConn() && n->fDisconnect;
    }));

    for (const CNode* node : vNodes) {
        peerLogic->FinalizeNode(*node);
    }
    connman->ClearTestNodes();
}

BOOST_AUTO_TEST_CASE(peer_discouragement)
{
    LOCK(NetEventsInterface::g_msgproc_mutex);

    auto banman = std::make_unique<BanMan>(m_args.GetDataDirBase() / "banlist", nullptr, DEFAULT_MISBEHAVING_BANTIME);
    auto connman = std::make_unique<ConnmanTestMsg>(0x1337, 0x1337, *m_node.addrman, *m_node.netgroupman, Params());
    auto peerLogic = PeerManager::make(*connman, *m_node.addrman, banman.get(), *m_node.chainman, *m_node.mempool, *m_node.warnings, {});

    CNetAddr tor_netaddr;
    BOOST_REQUIRE(
        tor_netaddr.SetSpecial("pg6mmjiyjmcrsslvykfwnntlaru7p5svn6y2ymmju6nubxndf4pscryd.onion"));
    const CService tor_service{tor_netaddr, Params().GetDefaultPort()};

    const std::array<CAddress, 3> addr{CAddress{ip(0xa0b0c001), NODE_NONE},
                                       CAddress{ip(0xa0b0c002), NODE_NONE},
                                       CAddress{tor_service, NODE_NONE}};

    const CNetAddr other_addr{ip(0xa0b0ff01)}; // Not any of addr[].

    std::array<CNode*, 3> nodes;

    banman->ClearBanned();
    NodeId id{0};
    nodes[0] = new CNode{id++,
                         /*sock=*/nullptr,
                         addr[0],
                         /*nKeyedNetGroupIn=*/0,
                         /*nLocalHostNonceIn=*/0,
                         CAddress(),
                         /*addrNameIn=*/"",
                         ConnectionType::INBOUND,
                         /*inbound_onion=*/false,
                         /*network_key=*/1};
    nodes[0]->SetCommonVersion(PROTOCOL_VERSION);
    peerLogic->InitializeNode(*nodes[0], NODE_NETWORK);
    nodes[0]->fSuccessfullyConnected = true;
    connman->AddTestNode(*nodes[0]);
    peerLogic->UnitTestMisbehaving(nodes[0]->GetId()); // Should be discouraged
    BOOST_CHECK(peerLogic->SendMessages(nodes[0]));

    BOOST_CHECK(banman->IsDiscouraged(addr[0]));
    BOOST_CHECK(nodes[0]->fDisconnect);
    BOOST_CHECK(!banman->IsDiscouraged(other_addr)); // Different address, not discouraged

    nodes[1] = new CNode{id++,
                         /*sock=*/nullptr,
                         addr[1],
                         /*nKeyedNetGroupIn=*/1,
                         /*nLocalHostNonceIn=*/1,
                         CAddress(),
                         /*addrNameIn=*/"",
                         ConnectionType::INBOUND,
                         /*inbound_onion=*/false,
                         /*network_key=*/1};
    nodes[1]->SetCommonVersion(PROTOCOL_VERSION);
    peerLogic->InitializeNode(*nodes[1], NODE_NETWORK);
    nodes[1]->fSuccessfullyConnected = true;
    connman->AddTestNode(*nodes[1]);
    BOOST_CHECK(peerLogic->SendMessages(nodes[1]));
    // [0] is still discouraged/disconnected.
    BOOST_CHECK(banman->IsDiscouraged(addr[0]));
    BOOST_CHECK(nodes[0]->fDisconnect);
    // [1] is not discouraged/disconnected yet.
    BOOST_CHECK(!banman->IsDiscouraged(addr[1]));
    BOOST_CHECK(!nodes[1]->fDisconnect);
    peerLogic->UnitTestMisbehaving(nodes[1]->GetId());
    BOOST_CHECK(peerLogic->SendMessages(nodes[1]));
    // Expect both [0] and [1] to be discouraged/disconnected now.
    BOOST_CHECK(banman->IsDiscouraged(addr[0]));
    BOOST_CHECK(nodes[0]->fDisconnect);
    BOOST_CHECK(banman->IsDiscouraged(addr[1]));
    BOOST_CHECK(nodes[1]->fDisconnect);

    // Make sure non-IP peers are discouraged and disconnected properly.

    nodes[2] = new CNode{id++,
                         /*sock=*/nullptr,
                         addr[2],
                         /*nKeyedNetGroupIn=*/1,
                         /*nLocalHostNonceIn=*/1,
                         CAddress(),
                         /*addrNameIn=*/"",
                         ConnectionType::OUTBOUND_FULL_RELAY,
                         /*inbound_onion=*/false,
                         /*network_key=*/2};
    nodes[2]->SetCommonVersion(PROTOCOL_VERSION);
    peerLogic->InitializeNode(*nodes[2], NODE_NETWORK);
    nodes[2]->fSuccessfullyConnected = true;
    connman->AddTestNode(*nodes[2]);
    peerLogic->UnitTestMisbehaving(nodes[2]->GetId());
    BOOST_CHECK(peerLogic->SendMessages(nodes[2]));
    BOOST_CHECK(banman->IsDiscouraged(addr[0]));
    BOOST_CHECK(banman->IsDiscouraged(addr[1]));
    BOOST_CHECK(banman->IsDiscouraged(addr[2]));
    BOOST_CHECK(nodes[0]->fDisconnect);
    BOOST_CHECK(nodes[1]->fDisconnect);
    BOOST_CHECK(nodes[2]->fDisconnect);

    for (CNode* node : nodes) {
        peerLogic->FinalizeNode(*node);
    }
    connman->ClearTestNodes();
}

BOOST_AUTO_TEST_CASE(peer_discouragement_disconnects_only_misbehaving_peer)
{
    LOCK(NetEventsInterface::g_msgproc_mutex);

    auto banman = std::make_unique<BanMan>(m_args.GetDataDirBase() / "banlist", nullptr, DEFAULT_MISBEHAVING_BANTIME);
    auto connman = std::make_unique<ConnmanTestMsg>(0x1337, 0x1337, *m_node.addrman, *m_node.netgroupman, Params());
    auto peerLogic = PeerManager::make(*connman, *m_node.addrman, banman.get(), *m_node.chainman, *m_node.mempool, *m_node.warnings, {});

    // Two inbound peers sharing one IP, e.g. clearnet peers behind the same Tor exit node.
    const CAddress addr{ip(0xa0b0c001), NODE_NONE};

    std::array<CNode*, 2> nodes;
    banman->ClearBanned();
    NodeId id{0};
    for (CNode*& node : nodes) {
        node = new CNode{id,
                         /*sock=*/nullptr,
                         addr,
                         /*nKeyedNetGroupIn=*/static_cast<uint64_t>(id),
                         /*nLocalHostNonceIn=*/static_cast<uint64_t>(id),
                         CAddress(),
                         /*addrNameIn=*/"",
                         ConnectionType::INBOUND,
                         /*inbound_onion=*/false,
                         /*network_key=*/1};
        ++id;
        node->SetCommonVersion(PROTOCOL_VERSION);
        peerLogic->InitializeNode(*node, NODE_NETWORK);
        node->fSuccessfullyConnected = true;
        connman->AddTestNode(*node);
    }

    peerLogic->UnitTestMisbehaving(nodes[0]->GetId());
    BOOST_CHECK(peerLogic->SendMessages(nodes[0]));

    BOOST_CHECK(banman->IsDiscouraged(addr));
    BOOST_CHECK(nodes[0]->fDisconnect);
    BOOST_CHECK(!nodes[1]->fDisconnect);

    for (CNode* node : nodes) {
        peerLogic->FinalizeNode(*node);
    }
    connman->ClearTestNodes();
}

BOOST_AUTO_TEST_CASE(DoS_bantime)
{
    LOCK(NetEventsInterface::g_msgproc_mutex);

    auto banman = std::make_unique<BanMan>(m_args.GetDataDirBase() / "banlist", nullptr, DEFAULT_MISBEHAVING_BANTIME);
    auto connman = std::make_unique<CConnman>(0x1337, 0x1337, *m_node.addrman, *m_node.netgroupman, Params());
    auto peerLogic = PeerManager::make(*connman, *m_node.addrman, banman.get(), *m_node.chainman, *m_node.mempool, *m_node.warnings, {});

    banman->ClearBanned();
    int64_t nStartTime = GetTime();
    SetMockTime(nStartTime); // Overrides future calls to GetTime()

    CAddress addr(ip(0xa0b0c001), NODE_NONE);
    NodeId id{0};
    CNode dummyNode{id++,
                    /*sock=*/nullptr,
                    addr,
                    /*nKeyedNetGroupIn=*/4,
                    /*nLocalHostNonceIn=*/4,
                    CAddress(),
                    /*addrNameIn=*/"",
                    ConnectionType::INBOUND,
                    /*inbound_onion=*/false,
                    /*network_key=*/1};
    dummyNode.SetCommonVersion(PROTOCOL_VERSION);
    peerLogic->InitializeNode(dummyNode, NODE_NETWORK);
    dummyNode.fSuccessfullyConnected = true;

    peerLogic->UnitTestMisbehaving(dummyNode.GetId());
    BOOST_CHECK(peerLogic->SendMessages(&dummyNode));
    BOOST_CHECK(banman->IsDiscouraged(addr));

    peerLogic->FinalizeNode(dummyNode);
}

// Reconsidering orphans must be interruptible: at most one orphan is accepted
// or rejected per ProcessMessages() call.
// See https://bitcoincore.org/en/2024/07/03/disclose-orphan-dos.
BOOST_FIXTURE_TEST_CASE(orphan_reconsideration_interruptible, TestChain100Setup)
{
    LOCK(NetEventsInterface::g_msgproc_mutex);

    ConnmanTestMsg& connman = static_cast<ConnmanTestMsg&>(*m_node.connman);
    PeerManager& peerman = *m_node.peerman;
    const CTxMemPool& mempool = *m_node.mempool;

    CNode peer{/*id=*/0,
               /*sock=*/nullptr,
               CAddress(ip(0xa0b0c001), NODE_NONE),
               /*nKeyedNetGroupIn=*/0,
               /*nLocalHostNonceIn=*/0,
               CAddress(),
               /*addrNameIn=*/"",
               ConnectionType::OUTBOUND_FULL_RELAY,
               /*inbound_onion=*/false,
               /*network_key=*/0};
    connman.Handshake(
        /*node=*/peer,
        /*successfully_connected=*/true,
        /*remote_services=*/ServiceFlags(NODE_NETWORK | NODE_WITNESS | NODE_REDUCED_DATA | NODE_PURITY_ASERT),
        /*local_services=*/ServiceFlags(NODE_NETWORK | NODE_WITNESS),
        /*version=*/PROTOCOL_VERSION,
        /*relay_txs=*/true);

    // Purity policy rejects bare-pubkey outputs, so pay to P2PKH instead of Core's P2PK.
    const CScript script{GetScriptForDestination(PKHash(coinbaseKey.GetPubKey()))};
    const int num_children{6};
    const auto parent{MakeTransactionRef(CreateValidMempoolTransaction(
        {m_coinbase_txns[0]}, {COutPoint{m_coinbase_txns[0]->GetHash(), 0}}, /*input_height=*/1, {coinbaseKey},
        std::vector<CTxOut>(num_children, CTxOut{5 * COIN, script}), /*submit=*/false))};

    const auto send_tx{[&](const CTransactionRef& tx) EXCLUSIVE_LOCKS_REQUIRED(NetEventsInterface::g_msgproc_mutex) {
        connman.FlushSendBuffer(peer); // Drop messages we sent, the transport is shared with the fake peer.
        BOOST_REQUIRE(connman.ReceiveMsgFrom(peer, NetMsg::Make(NetMsgType::TX, TX_WITH_WITNESS(*tx))));
        peer.fPauseSend = false;
        return connman.ProcessMessagesOnce(peer);
    }};

    // Children arrive first and become orphans. Half of them pay no fee and will be rejected.
    for (int i{0}; i < num_children; ++i) {
        const CAmount output_value{i % 2 ? 5 * COIN : 4 * COIN};
        send_tx(MakeTransactionRef(CreateValidMempoolTransaction(parent, i, /*input_height=*/101, coinbaseKey, script, output_value, /*submit=*/false)));
    }
    BOOST_CHECK_EQUAL(peerman.GetOrphanTransactions().size(), num_children);
    BOOST_CHECK_EQUAL(mempool.size(), 0U);

    // Accepting the parent schedules all children for reconsideration.
    BOOST_CHECK(send_tx(parent));
    BOOST_CHECK_EQUAL(peerman.GetOrphanTransactions().size(), num_children);
    BOOST_CHECK_EQUAL(mempool.size(), 1U);

    // Each call accepts or rejects exactly one orphan, whether it is valid or not.
    for (int i{1}; i <= num_children; ++i) {
        BOOST_CHECK(connman.ProcessMessagesOnce(peer));
        BOOST_CHECK_EQUAL(peerman.GetOrphanTransactions().size(), num_children - i);
    }
    BOOST_CHECK_EQUAL(mempool.size(), 1U + num_children / 2);
    BOOST_CHECK(!connman.ProcessMessagesOnce(peer));

    // Create a new parent for the purpose of testing a single orphan is reconsidered per call.
    mineBlocks(1);
    const int child_count{2};
    const auto new_parent{MakeTransactionRef(CreateValidMempoolTransaction(
        {m_coinbase_txns[1]}, {COutPoint{m_coinbase_txns[1]->GetHash(), 0}}, /*input_height=*/2, {coinbaseKey},
        std::vector<CTxOut>(child_count, CTxOut{5 * COIN, script}), /*submit=*/false))};

    // Now create 2 children. Each spends the parent and a non-existing input.
    for (int i{0}; i < child_count; ++i) {
        CMutableTransaction mtx;
        mtx.vin.emplace_back(COutPoint{new_parent->GetHash(), uint32_t(i)});
        mtx.vin.emplace_back(COutPoint{Txid::FromUint256(m_rng.rand256()), 0});
        mtx.vout.emplace_back(COIN, script);
        send_tx(MakeTransactionRef(mtx));
    }
    BOOST_CHECK_EQUAL(peerman.GetOrphanTransactions().size(), child_count);

    // Processing the parent will lead to processing a single orphan per run, even though each fails
    // on a missing-input error (orphanage size does not decrease).
    BOOST_CHECK(send_tx(new_parent));
    BOOST_CHECK(mempool.exists(GenTxid::Txid(new_parent->GetHash())));
    for (int i{0}; i < child_count; ++i) {
        BOOST_CHECK(connman.ProcessMessagesOnce(peer));
        BOOST_CHECK_EQUAL(peerman.GetOrphanTransactions().size(), child_count);
    }
    BOOST_CHECK(!connman.ProcessMessagesOnce(peer));

    peerman.FinalizeNode(peer);
}

BOOST_AUTO_TEST_SUITE_END()
