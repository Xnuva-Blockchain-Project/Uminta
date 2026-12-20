// Copyright (c) 2015-present The Bitcoin Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <arith_uint256.h>
#include <chain.h>
#include <crypto/pow/randomx_digest_cache.h>
#include <array>
#include <consensus/pow/retarget_arithmetic.h>
#include <consensus/pow/target_work.h>
#include <chainparams.h>
#include <pow.h>
#include <consensus/pow/pow_algorithm.h>
#include <test/util/random.h>
#include <test/util/common.h>
#include <test/util/setup_common.h>
#include <util/chaintype.h>

#include <stdexcept>
#include <utility>
#include <vector>

#include <boost/test/unit_test.hpp>

BOOST_FIXTURE_TEST_SUITE(pow_tests, BasicTestingSetup)

/* Test calculation of next difficulty target with no constraints applying */
BOOST_AUTO_TEST_CASE(get_next_work)
{
    const auto chainParams = CreateChainParams(*m_node.args, ChainType::MAIN);
    int64_t nLastRetargetTime = 1261130161; // Block #30240
    CBlockIndex pindexLast;
    pindexLast.nHeight = 32255;
    pindexLast.nTime = 1262152739;  // Block #32255
    pindexLast.nBits = 0x1d00ffff;

    // Here (and below): expected_nbits is calculated in
    // CalculateNextWorkRequired(); redoing the calculation here would be just
    // reimplementing the same code that is written in pow.cpp. Rather than
    // copy that code, we just hardcode the expected result.
    unsigned int expected_nbits = 0x1d03fffcU;
    BOOST_CHECK_EQUAL(CalculateNextWorkRequired(&pindexLast, nLastRetargetTime, chainParams->GetConsensus()), expected_nbits);
    BOOST_CHECK(PermittedDifficultyTransition(chainParams->GetConsensus(), pindexLast.nHeight+1, pindexLast.nBits, expected_nbits));
}

/* Test the constraint on the upper bound for next work */
BOOST_AUTO_TEST_CASE(get_next_work_pow_limit)
{
    const auto chainParams = CreateChainParams(*m_node.args, ChainType::MAIN);
    int64_t nLastRetargetTime = 1231006505; // Block #0
    CBlockIndex pindexLast;
    pindexLast.nHeight = 2015;
    pindexLast.nTime = 1233061996;  // Block #2015
    pindexLast.nBits = 0x1d00ffff;
    unsigned int expected_nbits = 0x1d03fffcU;
    BOOST_CHECK_EQUAL(CalculateNextWorkRequired(&pindexLast, nLastRetargetTime, chainParams->GetConsensus()), expected_nbits);
    BOOST_CHECK(PermittedDifficultyTransition(chainParams->GetConsensus(), pindexLast.nHeight+1, pindexLast.nBits, expected_nbits));
}

/* Test the constraint on the lower bound for actual time taken */
BOOST_AUTO_TEST_CASE(get_next_work_lower_limit_actual)
{
    const auto chainParams = CreateChainParams(*m_node.args, ChainType::MAIN);
    int64_t nLastRetargetTime = 1279297670; // One second before the last block
    CBlockIndex pindexLast;
    pindexLast.nHeight = 68543;
    pindexLast.nTime = 1279297671;  // Block #68543
    pindexLast.nBits = 0x1c05a3f4;
    unsigned int expected_nbits = 0x1c0168fdU;
    BOOST_CHECK_EQUAL(CalculateNextWorkRequired(&pindexLast, nLastRetargetTime, chainParams->GetConsensus()), expected_nbits);
    BOOST_CHECK(PermittedDifficultyTransition(chainParams->GetConsensus(), pindexLast.nHeight+1, pindexLast.nBits, expected_nbits));
    // Test that reducing nbits further would not be a PermittedDifficultyTransition.
    unsigned int invalid_nbits = expected_nbits-1;
    BOOST_CHECK(!PermittedDifficultyTransition(chainParams->GetConsensus(), pindexLast.nHeight+1, pindexLast.nBits, invalid_nbits));
}

/* Test the constraint on the upper bound for actual time taken */
BOOST_AUTO_TEST_CASE(get_next_work_upper_limit_actual)
{
    const auto chainParams = CreateChainParams(*m_node.args, ChainType::MAIN);
    int64_t nLastRetargetTime = 1263163443; // NOTE: Not an actual block time
    CBlockIndex pindexLast;
    pindexLast.nHeight = 46367;
    pindexLast.nTime = 1269211443;  // Block #46367
    pindexLast.nBits = 0x1c387f6f;
    unsigned int expected_nbits = 0x1d00e1fdU;
    BOOST_CHECK_EQUAL(CalculateNextWorkRequired(&pindexLast, nLastRetargetTime, chainParams->GetConsensus()), expected_nbits);
    BOOST_CHECK(PermittedDifficultyTransition(chainParams->GetConsensus(), pindexLast.nHeight+1, pindexLast.nBits, expected_nbits));
    // Test that increasing nbits further would not be a PermittedDifficultyTransition.
    unsigned int invalid_nbits = expected_nbits+1;
    BOOST_CHECK(!PermittedDifficultyTransition(chainParams->GetConsensus(), pindexLast.nHeight+1, pindexLast.nBits, invalid_nbits));
}

BOOST_AUTO_TEST_CASE(CheckProofOfWork_test_negative_target)
{
    const auto consensus = CreateChainParams(*m_node.args, ChainType::MAIN)->GetConsensus();
    uint256 hash;
    unsigned int nBits;
    nBits = UintToArith256(consensus.powLimit).GetCompact(true);
    hash = uint256{1};
    BOOST_CHECK(!CheckProofOfWork(hash, nBits, consensus));
}

BOOST_AUTO_TEST_CASE(CheckProofOfWork_test_overflow_target)
{
    const auto consensus = CreateChainParams(*m_node.args, ChainType::MAIN)->GetConsensus();
    uint256 hash;
    unsigned int nBits{~0x00800000U};
    hash = uint256{1};
    BOOST_CHECK(!CheckProofOfWork(hash, nBits, consensus));
}

BOOST_AUTO_TEST_CASE(CheckProofOfWork_test_too_easy_target)
{
    const auto consensus = CreateChainParams(*m_node.args, ChainType::MAIN)->GetConsensus();
    uint256 hash;
    unsigned int nBits;
    arith_uint256 nBits_arith = UintToArith256(consensus.powLimit);
    nBits_arith *= 2;
    nBits = nBits_arith.GetCompact();
    hash = uint256{1};
    BOOST_CHECK(!CheckProofOfWork(hash, nBits, consensus));
}

BOOST_AUTO_TEST_CASE(CheckProofOfWork_test_biger_hash_than_target)
{
    const auto consensus = CreateChainParams(*m_node.args, ChainType::MAIN)->GetConsensus();
    uint256 hash;
    unsigned int nBits;
    arith_uint256 hash_arith = UintToArith256(consensus.powLimit);
    nBits = hash_arith.GetCompact();
    hash_arith *= 2; // hash > nBits
    hash = ArithToUint256(hash_arith);
    BOOST_CHECK(!CheckProofOfWork(hash, nBits, consensus));
}

BOOST_AUTO_TEST_CASE(CheckProofOfWork_test_zero_target)
{
    const auto consensus = CreateChainParams(*m_node.args, ChainType::MAIN)->GetConsensus();
    uint256 hash;
    unsigned int nBits;
    arith_uint256 hash_arith{0};
    nBits = hash_arith.GetCompact();
    hash = ArithToUint256(hash_arith);
    BOOST_CHECK(!CheckProofOfWork(hash, nBits, consensus));
}

BOOST_AUTO_TEST_CASE(GetBlockProofEquivalentTime_test)
{
    const auto chainParams = CreateChainParams(*m_node.args, ChainType::MAIN);
    std::vector<CBlockIndex> blocks(10000);
    for (int i = 0; i < 10000; i++) {
        blocks[i].pprev = i ? &blocks[i - 1] : nullptr;
        blocks[i].nHeight = i;
        blocks[i].nTime = 1269211443 + i * chainParams->GetConsensus().nPowTargetSpacing;
        blocks[i].nBits = 0x207fffff; /* target 0x7fffff000... */
        blocks[i].nChainWork = i ? blocks[i - 1].nChainWork + GetBlockProof(blocks[i - 1]) : arith_uint256(0);
    }

    for (int j = 0; j < 1000; j++) {
        CBlockIndex *p1 = &blocks[m_rng.randrange(10000)];
        CBlockIndex *p2 = &blocks[m_rng.randrange(10000)];
        CBlockIndex *p3 = &blocks[m_rng.randrange(10000)];

        int64_t tdiff = GetBlockProofEquivalentTime(*p1, *p2, *p3, chainParams->GetConsensus());
        BOOST_CHECK_EQUAL(tdiff, p1->GetBlockTime() - p2->GetBlockTime());
    }
}

void sanity_check_chainparams(const ArgsManager& args, ChainType chain_type)
{
    const auto chainParams = CreateChainParams(args, chain_type);
    const auto consensus = chainParams->GetConsensus();

    // hash genesis is correct
    BOOST_CHECK_EQUAL(consensus.hashGenesisBlock, chainParams->GenesisBlock().GetHash());

    // target timespan is an even multiple of spacing
    BOOST_CHECK_EQUAL(consensus.nPowTargetTimespan % consensus.nPowTargetSpacing, 0);

    // genesis nBits is positive, doesn't overflow and is lower than powLimit
    arith_uint256 pow_compact;
    bool neg, over;
    pow_compact.SetCompact(chainParams->GenesisBlock().nBits, &neg, &over);
    BOOST_CHECK(!neg && pow_compact != 0);
    BOOST_CHECK(!over);
    BOOST_CHECK(UintToArith256(consensus.powLimit) >= pow_compact);

    // check max target * 4*nPowTargetTimespan doesn't overflow -- see pow.cpp:CalculateNextWorkRequired()
    if (!consensus.fPowNoRetargeting) {
        arith_uint256 targ_max{UintToArith256(uint256{"ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff"})};
        targ_max /= consensus.nPowTargetTimespan*4;
        BOOST_CHECK(UintToArith256(consensus.powLimit) < targ_max);
    }
}

BOOST_AUTO_TEST_CASE(ChainParams_MAIN_sanity)
{
    sanity_check_chainparams(*m_node.args, ChainType::MAIN);
}

BOOST_AUTO_TEST_CASE(ChainParams_REGTEST_sanity)
{
    sanity_check_chainparams(*m_node.args, ChainType::REGTEST);
}

BOOST_AUTO_TEST_CASE(ChainParams_TESTNET_sanity)
{
    BOOST_CHECK_THROW(sanity_check_chainparams(*m_node.args, ChainType::TESTNET), std::runtime_error);
}

BOOST_AUTO_TEST_CASE(ChainParams_TESTNET4_sanity)
{
    BOOST_CHECK_THROW(sanity_check_chainparams(*m_node.args, ChainType::TESTNET4), std::runtime_error);
}

BOOST_AUTO_TEST_CASE(ChainParams_SIGNET_sanity)
{
    BOOST_CHECK_THROW(sanity_check_chainparams(*m_node.args, ChainType::SIGNET), std::runtime_error);
}


// RandomX activation boundary policy. This fixture does not enable mainnet.
BOOST_AUTO_TEST_CASE(randomx_activation_boundary)
{
    auto params = CreateChainParams(*m_node.args, ChainType::MAIN)->GetConsensus();

    // Exercise actual mainnet candidate configuration, not an override.
    BOOST_REQUIRE_EQUAL(params.randomx_activation_height, 19000);
    BOOST_REQUIRE_EQUAL(params.randomx_seed_epoch_length, 2048);

    using xnuva::consensus_pow::PoWAlgorithm;
    using xnuva::consensus_pow::SelectPoWAlgorithm;
    using xnuva::consensus_pow::RandomXSeedHeight;

    BOOST_CHECK_EQUAL(params.nRecoveryActivationHeight, 18000);
    BOOST_REQUIRE(SelectPoWAlgorithm(params.nRecoveryActivationHeight, params));
    BOOST_CHECK(*SelectPoWAlgorithm(params.nRecoveryActivationHeight, params) == PoWAlgorithm::Scrypt);
    BOOST_CHECK(!RandomXSeedHeight(params.nRecoveryActivationHeight, params));

    BOOST_REQUIRE(SelectPoWAlgorithm(18999, params));
    BOOST_CHECK(*SelectPoWAlgorithm(18999, params) == PoWAlgorithm::Scrypt);

    BOOST_REQUIRE(SelectPoWAlgorithm(19000, params));
    BOOST_CHECK(*SelectPoWAlgorithm(19000, params) == PoWAlgorithm::RandomX);

    BOOST_CHECK(!RandomXSeedHeight(18999, params));

    for (int height : {19000, 19001, 21047}) {
        BOOST_REQUIRE(RandomXSeedHeight(height, params));
        BOOST_CHECK_EQUAL(*RandomXSeedHeight(height, params), 18999);
    }

    BOOST_REQUIRE(RandomXSeedHeight(21048, params));
    BOOST_CHECK_EQUAL(*RandomXSeedHeight(21048, params), 21047);

    BOOST_REQUIRE(RandomXSeedHeight(23096, params));
    BOOST_CHECK_EQUAL(*RandomXSeedHeight(23096, params), 23095);
}

BOOST_AUTO_TEST_CASE(randomx_difficulty_continuity)
{
    auto params = CreateChainParams(*m_node.args, ChainType::MAIN)->GetConsensus();

    BOOST_REQUIRE_EQUAL(params.randomx_activation_height, 19000);
    BOOST_REQUIRE_EQUAL(params.randomx_seed_epoch_length, 2048);

    BOOST_REQUIRE_EQUAL(params.DifficultyAdjustmentInterval(), 2);
    BOOST_CHECK(!params.fPowNoRetargeting);

    // Artificial, isolated chain indexes: no real blocks or wallet data.
    CBlockIndex blocks[5];

    for (int i = 0; i < 5; ++i) {
        blocks[i].nHeight = 18997 + i;
        blocks[i].nTime = 1800000000 + 300 * i;
        blocks[i].nBits = 0x1e01103e;
        blocks[i].pprev = i ? &blocks[i - 1] : nullptr;
    }

    CBlockHeader candidate;

    // Height 19000: first RandomX block and retarget boundary.
    candidate.nTime = blocks[2].nTime + 300;
    BOOST_CHECK_EQUAL(
        GetNextWorkRequired(&blocks[2], &candidate, params),
        0x1e01103eU);

    // Height 19001: RandomX continues, without retarget.
    candidate.nTime = blocks[3].nTime + 300;
    BOOST_CHECK_EQUAL(
        GetNextWorkRequired(&blocks[3], &candidate, params),
        0x1e01103eU);

    // Height 19002: next two-block retarget boundary.
    candidate.nTime = blocks[4].nTime + 300;
    BOOST_CHECK_EQUAL(
        GetNextWorkRequired(&blocks[4], &candidate, params),
        0x1e01103eU);
}

BOOST_AUTO_TEST_CASE(aurzola_retarget_fast_slow_and_clamped)
{
    const auto params=CreateChainParams(*m_node.args,ChainType::MAIN)->GetConsensus();
    BOOST_REQUIRE_EQUAL(params.DifficultyAdjustmentInterval(),2);
    BOOST_REQUIRE_EQUAL(params.nPowTargetSpacing,300);
    BOOST_REQUIRE_EQUAL(params.nPowTargetTimespan,600);
    BOOST_CHECK(!params.fPowAllowMinDifficultyBlocks);
    const unsigned base=0x1d010000U;
    CBlockIndex blocks[3];
    for (int j=0;j<3;++j) {
        blocks[j].nHeight=18997+j;
        blocks[j].pprev=j?&blocks[j-1]:nullptr;
        blocks[j].nBits=base;
    }
    CBlockHeader candidate;
    for (const auto& entry : std::vector<std::pair<unsigned,unsigned>>{
        {1,0x1c400000U},{150,0x1c400000U},{300,0x1d008000U},
        {600,base},{1200,0x1d020000U},{2400,0x1d040000U},{3600,0x1d040000U}}) {
        blocks[0].nTime=1800000000;
        blocks[1].nTime=1800000000+entry.first/2;
        blocks[2].nTime=1800000000+entry.first;
        candidate.nTime=blocks[2].nTime+300;
        BOOST_CHECK_EQUAL(GetNextWorkRequired(&blocks[2],&candidate,params),entry.second);
        BOOST_CHECK(PermittedDifficultyTransition(params,19000,base,entry.second));
    }
    BOOST_CHECK(!PermittedDifficultyTransition(params,19000,base,0x1c3fffffU));
    BOOST_CHECK(!PermittedDifficultyTransition(params,19000,base,0x1d040001U));
    BOOST_CHECK(!PermittedDifficultyTransition(params,19001,base,0x1d020000U));
    BOOST_CHECK(PermittedDifficultyTransition(params,19001,base,base));
}

// Deliberately small exact integer fixtures with the native fixed-width type.
BOOST_AUTO_TEST_CASE(neutral_legacy_retarget_arithmetic)
{
    using xnuva::consensus_pow::ScaleLegacyTarget;
    const arith_uint256 limit{1000};
    BOOST_CHECK(ScaleLegacyTarget(arith_uint256{101}, limit, 3, 2) == 151);
    // High-bit branch discards an odd low bit before scaling, then shifts back.
    BOOST_CHECK(ScaleLegacyTarget(arith_uint256{513}, limit, 3, 2) == 768);
    BOOST_CHECK(ScaleLegacyTarget(arith_uint256{513}, limit, 1, 3) == 170);
    BOOST_CHECK(ScaleLegacyTarget(arith_uint256{513}, limit, 4, 1) == 1000);
    // Independent synthetic limit / period configuration.
    const arith_uint256 other_limit{2000};
    BOOST_CHECK(ScaleLegacyTarget(arith_uint256{1025}, other_limit, 5, 4) == 1280);
    BOOST_CHECK(ScaleLegacyTarget(arith_uint256{1023}, other_limit, 5, 4) == 1278);
}

BOOST_AUTO_TEST_CASE(neutral_target_work_contract)
{
    using namespace xnuva::consensus_pow;
    // Compact 0x01010000 decodes to 1, giving 2^255 work.
    const auto one = DecodePositiveTarget<arith_uint256>(0x01010000U);
    BOOST_REQUIRE(one.has_value());
    BOOST_CHECK(*one == 1);
    arith_uint256 expected{1};
    expected <<= 255;
    BOOST_CHECK(WorkForCompact<arith_uint256>(0x01010000U) == expected);
    BOOST_CHECK(GetBitsProof(0x01010000U) == expected);
    // 0x01030000 decodes to 3; 2^256 / 4 = 2^254.
    expected >>= 1;
    BOOST_CHECK(WorkForCompact<arith_uint256>(0x01030000U) == expected);
    BOOST_CHECK(!DecodeLimitedTarget<arith_uint256>(0x01030000U, arith_uint256{2}));
    BOOST_CHECK(DecodeLimitedTarget<arith_uint256>(0x01030000U, arith_uint256{3}).has_value());
    for (const auto bits : {0U, 0x01810000U, 0x23010000U}) {
        BOOST_CHECK(!DecodePositiveTarget<arith_uint256>(bits));
        BOOST_CHECK(WorkForCompact<arith_uint256>(bits) == 0);
        BOOST_CHECK(GetBitsProof(bits) == 0);
    }
}

BOOST_AUTO_TEST_SUITE_END()


BOOST_AUTO_TEST_SUITE(randomx_digest_cache_tests)

BOOST_AUTO_TEST_CASE(exact_header_and_seed_identity_and_bounded_eviction)
{
    using Header = std::array<unsigned char, 80>;
    using Key = std::pair<Header, uint256>;
    xnuva::pow::RandomXDigestCache<Key, uint256, 2> cache;
    const uint256 seed1{"0000000000000000000000000000000000000000000000000000000000000001"};
    const uint256 seed2{"0100000000000000000000000000000000000000000000000000000000000001"};
    const uint256 digest1{"0000000000000000000000000000000000000000000000000000000000000003"};
    const uint256 digest2{"0000000000000000000000000000000000000000000000000000000000000004"};
    Header h1{}, h2{};
    h2.back() = 1;
    const Key a{h1, seed1}, b{h1, seed2}, c{h2, seed1};
    BOOST_CHECK(!cache.Find(a));
    cache.Remember(a, digest1);
    BOOST_REQUIRE(cache.Find(a).has_value());
    BOOST_CHECK(*cache.Find(a) == digest1);
    BOOST_CHECK(!cache.Find(b));
    BOOST_CHECK(!cache.Find(c));
    cache.Remember(a, digest2); // retain existing digest, not overwrite
    BOOST_CHECK(*cache.Find(a) == digest1);
    cache.Remember(b, digest2);
    BOOST_CHECK(*cache.Find(b) == digest2);
    cache.Remember(c, digest1); // clear-on-full behaviour is preserved
    BOOST_CHECK(!cache.Find(a));
    BOOST_CHECK(!cache.Find(b));
    BOOST_CHECK(*cache.Find(c) == digest1);
    cache.Remember(a, digest1);
    cache.Remember(a, digest2); // duplicate at capacity also clears
    BOOST_CHECK(!cache.Find(c));
    BOOST_CHECK(*cache.Find(a) == digest2);
}

BOOST_AUTO_TEST_SUITE_END()
