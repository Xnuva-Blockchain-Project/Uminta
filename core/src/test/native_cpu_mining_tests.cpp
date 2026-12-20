// SPDX-License-Identifier: MIT
#include <node/cpu_mining.h>
#include <chain.h>
#include <chain_identity_security.h>
#include <string_view>
#include <common/args.h>
#include <script/script.h>
#include <pow.h>
#include <primitives/block.h>
#include <crypto/pow/randomx.h>
#include <array>
#include <stop_token>
#include <test/util/setup_common.h>
#include <validation.h>
#include <boost/test/unit_test.hpp>
#include <chrono>
#include <thread>
using namespace std::chrono_literals;

BOOST_FIXTURE_TEST_SUITE(native_cpu_mining_tests, RegTestingSetup)

BOOST_AUTO_TEST_CASE(opt_in_and_continuous_transition)
{
    const CScript script=CScript()<<OP_TRUE;
    BOOST_CHECK_THROW(node::CpuMiningSession(m_node,CScript{},1),std::runtime_error);
    BOOST_CHECK_THROW(node::CpuMiningSession(m_node,script,0),std::runtime_error);
    {
        LOCK(cs_main);
        BOOST_REQUIRE_EQUAL(m_node.chainman->ActiveChain().Height(),0);
    }
    node::CpuMiningSession miner(m_node,script,2);
    const auto deadline=std::chrono::steady_clock::now()+300s;
    while(miner.status().accepted<3 && std::chrono::steady_clock::now()<deadline) {
        BOOST_REQUIRE(miner.status().state!="Mining error");
        std::this_thread::sleep_for(100ms);
    }
    BOOST_REQUIRE_GE(miner.status().accepted,3U);
    miner.requestStop();
    const auto stop_deadline=std::chrono::steady_clock::now()+180s;
    while(!miner.status().finished && std::chrono::steady_clock::now()<stop_deadline)
        std::this_thread::sleep_for(100ms);
    BOOST_REQUIRE(miner.status().finished);
    BOOST_CHECK(miner.status().state=="Stopped");
    int height;
    {
        LOCK(cs_main);
        height=m_node.chainman->ActiveChain().Height();
        BOOST_CHECK_GE(height,3);
    }
    std::this_thread::sleep_for(500ms);
    {
        LOCK(cs_main);
        BOOST_CHECK_EQUAL(m_node.chainman->ActiveChain().Height(),height);
    }
    BOOST_CHECK_EQUAL(miner.status().accepted,static_cast<std::uint64_t>(height));
}

BOOST_AUTO_TEST_CASE(immediate_stop_and_restart)
{
    const CScript script=CScript()<<OP_TRUE;
    for (unsigned i=0;i<3;++i) {
        node::CpuMiningSession miner(m_node,script,2);
        miner.requestStop();
        const auto deadline=std::chrono::steady_clock::now()+30s;
        while(!miner.status().finished && std::chrono::steady_clock::now()<deadline)
            std::this_thread::sleep_for(20ms);
        BOOST_REQUIRE(miner.status().finished);
        BOOST_CHECK_EQUAL(miner.status().state,"Stopped");
        BOOST_CHECK_EQUAL(miner.status().hashes_per_second,0);
    }
}

// Isolated harder-target proof search, not a change to regtest or mainnet rules.
BOOST_AUTO_TEST_CASE(accelerated_harder_target_reference_parity)
{
    const std::array<std::byte,32> seed{};
    xnuva::pow::RandomXFullHasher full(seed,1,std::stop_token{});
    xnuva::pow::RandomXLightHasher light(seed);
    const auto& consensus=m_node.chainman->GetConsensus();
    CBlockHeader header;
    header.nVersion=1;
    header.nTime=1800000000;
    header.nBits=0x1f0fffffU; // approximately one qualifying digest in 4096
    constexpr uint32_t limit=65536;
    for (unsigned round=0;round<2;++round) {
        ++header.nTime;
        bool found=false;
        unsigned misses=0;
        for (uint32_t nonce=0;nonce<limit;++nonce) {
            header.nNonce=nonce;
            const auto digest=full.HashHeader(header);
            if (!CheckProofOfWork(digest,header.nBits,consensus)) {
                ++misses;
                continue;
            }
            const auto reference=light.HashHeader(header);
            BOOST_REQUIRE(reference==digest);
            BOOST_REQUIRE(CheckProofOfWork(reference,header.nBits,consensus));
            found=true;
            break;
        }
        BOOST_TEST_MESSAGE("Harder target round " << round << ": " << misses << " non-qualifying hashes");
        BOOST_REQUIRE(found);
    }
}

BOOST_AUTO_TEST_SUITE_END()

BOOST_FIXTURE_TEST_SUITE(native_mainnet_mining_gate_tests, TestingSetup)
BOOST_AUTO_TEST_CASE(default_disabled_and_unsynchronised_rejected)
{
    const CScript script=CScript()<<OP_TRUE;
    BOOST_CHECK(!node::CpuMiningReady(m_node));
    BOOST_CHECK_THROW(node::CpuMiningSession(m_node,script,2),std::runtime_error);
    m_node.args->ForceSetArg("-enablemainnetmining","1");
    BOOST_CHECK(!node::CpuMiningReady(m_node));
    BOOST_CHECK_THROW(node::CpuMiningSession(m_node,script,2),std::runtime_error);
}
BOOST_AUTO_TEST_SUITE_END()


BOOST_AUTO_TEST_SUITE(historical_mining_readiness_tests)

BOOST_AUTO_TEST_CASE(unchanged_historical_identity_and_exact_parent_recovery)
{
    LOCK(cs_main);
    namespace gate = xnuva::security;
    constexpr std::string_view genesis =
        "0000000000000000000000000000000000000000000000000000000000000001";
    constexpr std::string_view block1 =
        "0000000000000000000000000000000000000000000000000000000000000002";
    constexpr std::string_view block2 =
        "0000000000000000000000000000000000000000000000000000000000000003";
    constexpr std::string_view work =
        "0000000000000000000000000000000000000000000000000000000000000007";
    const std::array<uint256, 3> hashes{uint256{genesis}, uint256{block1}, uint256{block2}};
    std::array<CBlockIndex, 3> index{};
    constexpr int64_t now = 1000000;
    for (int i = 0; i != 3; ++i) {
        index[i].nHeight = i;
        index[i].pprev = i ? &index[i-1] : nullptr;
        index[i].phashBlock = &hashes[i];
        index[i].nChainWork = UintToArith256(uint256{work});
        index[i].nStatus = BLOCK_VALID_SCRIPTS;
        index[i].nTime = now - 2 * 60 * 60;
        index[i].BuildSkip();
    }
    const auto* tip = &index[2];
    const gate::ChainIdentityPolicy identity{1, genesis, block1, block1, work, true};
    const gate::StaleTipRecoveryPolicy recovery{2, block2, work};
    BOOST_CHECK(gate::CanCreateProductionBlock(identity, tip, false, true));
    BOOST_CHECK(!gate::CanCreateProductionBlock(identity, tip, true, true));
    BOOST_CHECK(!gate::CanCreateProductionBlock(identity, tip, false, false));
    BOOST_CHECK(!gate::CanCreateProductionBlock(identity, nullptr, false, true));
    auto wrong = identity;
    wrong.genesis_hash = block2;
    BOOST_CHECK(!gate::CanCreateProductionBlock(wrong, tip, false, true));
    wrong = identity;
    wrong.production_block_creation_enabled = false;
    BOOST_CHECK(!gate::CanCreateProductionBlock(wrong, tip, false, true));
    BOOST_CHECK(gate::CanRecoverStaleTip(identity, recovery, tip, tip, false, true, true, now));
    BOOST_CHECK(!gate::CanRecoverStaleTip(identity, recovery, tip, tip, false, true, false, now));
    BOOST_CHECK(!gate::CanRecoverStaleTip(identity, recovery, tip, tip, true, true, true, now));
    BOOST_CHECK(!gate::CanRecoverStaleTip(identity, recovery, tip, tip, false, false, true, now));
    BOOST_CHECK(!gate::CanRecoverStaleTip(identity, recovery, tip, &index[1], false, true, true, now));
    auto incorrect = recovery;
    incorrect.hash = block1;
    BOOST_CHECK(!gate::CanRecoverStaleTip(identity, incorrect, tip, tip, false, true, true, now));
    index[2].nTime = now - 2 * 60 * 60 + 1;
    BOOST_CHECK(!gate::CanRecoverStaleTip(identity, recovery, tip, tip, false, true, true, now));
    index[2].nTime = now - 7 * 24 * 60 * 60;
    BOOST_CHECK(gate::CanRecoverStaleTip(identity, recovery, tip, tip, false, true, true, now));
    index[2].nTime -= 1;
    BOOST_CHECK(!gate::CanRecoverStaleTip(identity, recovery, tip, tip, false, true, true, now));
    index[2].nTime = now - 2 * 60 * 60;
    index[2].nStatus = BLOCK_VALID_TREE;
    BOOST_CHECK(!gate::CanRecoverStaleTip(identity, recovery, tip, tip, false, true, true, now));
}

BOOST_AUTO_TEST_SUITE_END()
