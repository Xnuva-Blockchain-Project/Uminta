// Copyright (c) 2020-present The Bitcoin Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.
//
#include <chainparams.h>
#include <consensus/amount.h>
#include <consensus/validation.h>
#include <node/kernel_notifications.h>
#include <kernel/coinstats.h>
#include <txdb.h>
#include <random.h>
#include <rpc/blockchain.h>
#include <script/script.h>
#include <sync.h>
#include <test/util/chainstate.h>
#include <test/util/common.h>
#include <test/util/coins.h>
#include <test/util/random.h>
#include <test/util/setup_common.h>
#include <uint256.h>
#include <util/check.h>
#include <validation.h>
#include <validationinterface.h>

#include <iostream>
#include <vector>

#include <boost/test/unit_test.hpp>

BOOST_FIXTURE_TEST_SUITE(validation_chainstate_tests, ChainTestingSetup)

//! Test resizing coins-related Chainstate caches during runtime.
//!
BOOST_AUTO_TEST_CASE(validation_chainstate_resize_caches)
{
    ChainstateManager& manager = *Assert(m_node.chainman);
    CTxMemPool& mempool = *Assert(m_node.mempool);
    Chainstate& c1 = WITH_LOCK(cs_main, return manager.InitializeChainstate(&mempool));
    c1.InitCoinsDB(
        /*cache_size_bytes=*/1 << 23, /*in_memory=*/true, /*should_wipe=*/false);
    WITH_LOCK(::cs_main, c1.InitCoinsCache(1 << 23));
    BOOST_REQUIRE(c1.LoadGenesisBlock()); // Need at least one block loaded to be able to flush caches

    // Add a coin to the in-memory cache, upsize once, then downsize.
    {
        LOCK(::cs_main);
        const auto outpoint = AddTestCoin(m_rng, c1.CoinsTip());

        // Set a meaningless bestblock value in the coinsview cache - otherwise we won't
        // flush during ResizecoinsCaches() and will subsequently hit an assertion.
        c1.CoinsTip().SetBestBlock(m_rng.rand256());

        BOOST_CHECK(c1.CoinsTip().HaveCoinInCache(outpoint));

        c1.ResizeCoinsCaches(
            1 << 24,  // upsizing the coinsview cache
            1 << 22  // downsizing the coinsdb cache
        );

        // View should still have the coin cached, since we haven't destructed the cache on upsize.
        BOOST_CHECK(c1.CoinsTip().HaveCoinInCache(outpoint));

        c1.ResizeCoinsCaches(
            1 << 22,  // downsizing the coinsview cache
            1 << 23  // upsizing the coinsdb cache
        );

        // The view cache should be empty since we had to destruct to downsize.
        BOOST_CHECK(!c1.CoinsTip().HaveCoinInCache(outpoint));
    }
}

BOOST_FIXTURE_TEST_CASE(connect_tip_does_not_cache_inputs_on_failed_connect, TestChain100Setup)
{
    Chainstate& chainstate{Assert(m_node.chainman)->ActiveChainstate()};

    COutPoint outpoint;
    {
        LOCK(cs_main);
        outpoint = AddTestCoin(m_rng, chainstate.CoinsTip());
        chainstate.CoinsTip().Flush(/*reallocate_cache=*/false);
    }

    CMutableTransaction tx;
    tx.vin.emplace_back(outpoint);
    tx.vout.emplace_back(MAX_MONEY, CScript{} << OP_TRUE);

    const auto tip{WITH_LOCK(cs_main, return chainstate.m_chain.Tip()->GetBlockHash())};
    const CBlock block{CreateBlock({tx}, CScript{} << OP_TRUE, chainstate)};
    BOOST_CHECK(Assert(m_node.chainman)->ProcessNewBlock(std::make_shared<CBlock>(block), true, true, nullptr));

    LOCK(cs_main);
    BOOST_CHECK_EQUAL(tip, chainstate.m_chain.Tip()->GetBlockHash()); // block rejected
    BOOST_CHECK(!chainstate.CoinsTip().HaveCoinInCache(outpoint));    // input not cached
}

//! Test UpdateTip behavior for both active and background chainstates.
//!
//! When run on the background chainstate, UpdateTip should do a subset
//! of what it does for the active chainstate.

struct DenzuveSnapshotNotificationSetup
    : public TestChainExtended100Setup
{
    DenzuveSnapshotNotificationSetup()
        : TestChainExtended100Setup{
            TestOpts{
                .denzuve_snapshot_reference = true,
            }}
    {
    }
};

BOOST_FIXTURE_TEST_CASE(chainstate_update_tip, DenzuveSnapshotNotificationSetup)
{
    ChainstateManager& chainman = *Assert(m_node.chainman);
    const auto get_notify_tip{[&]() {
        LOCK(m_node.notifications->m_tip_block_mutex);
        BOOST_REQUIRE(m_node.notifications->TipBlock());
        return *m_node.notifications->TipBlock();
    }};
    uint256 curr_tip = get_notify_tip();

    // Mine 10 more blocks, putting at us height 110 where a valid assumeutxo value can
    // be found.
    mineBlocks(10);

    BOOST_REQUIRE_EQUAL(
        WITH_LOCK(cs_main, return chainman.ActiveHeight()),
        110);

    const auto reference =
        chainman.GetParams().AssumeutxoForHeight(110);

    BOOST_REQUIRE(reference.has_value());

    BOOST_REQUIRE(
        WITH_LOCK(cs_main,
            return chainman.ActiveTip()->GetBlockHash()) ==
        reference->blockhash);

    // After adding some blocks to the tip, best block should have changed.
    BOOST_CHECK(get_notify_tip() != curr_tip);

    // Grab block 1 from disk; we'll add it to the background chain later.
    std::shared_ptr<CBlock> pblockone = std::make_shared<CBlock>();
    {
        LOCK(::cs_main);
        chainman.m_blockman.ReadBlock(*pblockone, *chainman.ActiveChain()[1]);
    }

    BOOST_REQUIRE(CreateAndActivateUTXOSnapshot(
        this, NoMalleation, /*reset_chainstate=*/ true));

    // Ensure our active chain is the snapshot chainstate.
    BOOST_CHECK(WITH_LOCK(::cs_main, return chainman.CurrentChainstate().m_from_snapshot_blockhash));

    curr_tip = get_notify_tip();

    // Mine a new block on top of the activated snapshot chainstate.
    mineBlocks(1);  // Defined in TestChain100Setup.

    // After adding some blocks to the snapshot tip, best block should have changed.
    BOOST_CHECK(get_notify_tip() != curr_tip);

    curr_tip = get_notify_tip();

    Chainstate& background_cs{*Assert(WITH_LOCK(::cs_main, return chainman.HistoricalChainstate()))};

    // Append the first block to the background chain.
    BlockValidationState state;
    CBlockIndex* pindex = nullptr;
    const CChainParams& chainparams = Params();
    bool newblock = false;

    // TODO: much of this is inlined from ProcessNewBlock(); just reuse PNB()
    // once it is changed to support multiple chainstates.
    {
        LOCK(::cs_main);
        bool checked = CheckBlock(*pblockone, state, chainparams.GetConsensus());
        BOOST_CHECK(checked);
        bool accepted = chainman.AcceptBlock(
            pblockone, state, &pindex, true, nullptr, &newblock, true);
        BOOST_CHECK(accepted);
    }

    // UpdateTip is called here
    bool block_added = background_cs.ActivateBestChain(state, pblockone);

    // Ensure tip is as expected
    BOOST_CHECK_EQUAL(background_cs.m_chain.Tip()->GetBlockHash(), pblockone->GetHash());

    // get_notify_tip() should be unchanged after adding a block to the background
    // validation chain.
    BOOST_CHECK(block_added);
    BOOST_CHECK_EQUAL(curr_tip, get_notify_tip());
}


// Generate an authentic native reference commitment from
// a fully validated deterministic chain, not a snapshot.
//
// This is test-only reference generation. It does not
// register trusted snapshot metadata or activate snapshots.
BOOST_FIXTURE_TEST_CASE(
    denzuve_native_snapshot_reference,
    TestChainExtended100Setup)
{
    auto& manager = *Assert(m_node.chainman);

    BOOST_REQUIRE_EQUAL(
        WITH_LOCK(cs_main, return manager.ActiveHeight()),
        100);

    BOOST_REQUIRE(
        manager.GetParams().GetAvailableSnapshotHeights().empty());

    mineBlocks(10);

    m_node.validation_signals->SyncWithValidationInterfaceQueue();

    LOCK(cs_main);

    auto& chainstate = manager.ActiveChainstate();
    const auto* tip = manager.ActiveChain().Tip();

    BOOST_REQUIRE(tip != nullptr);
    BOOST_REQUIRE_EQUAL(tip->nHeight, 110);
    BOOST_REQUIRE_EQUAL(m_coinbase_txns.size(), 110U);

    BOOST_REQUIRE(
        manager.ActiveChain().Genesis()->GetBlockHash() ==
        manager.GetConsensus().hashGenesisBlock);

    BOOST_REQUIRE(
        !manager.GetParams().AssumeutxoForHeight(110));

    BOOST_REQUIRE(
        !manager.GetParams().AssumeutxoForBlockhash(
            tip->GetBlockHash()));

    BOOST_REQUIRE(
        !manager.CurrentChainstate().m_from_snapshot_blockhash);

    BOOST_REQUIRE(tip->IsValid(BLOCK_VALID_SCRIPTS));

    // Flush the already-validated UTXO cache before
    // independently calculating its serialized commitment.
    chainstate.CoinsTip().Flush(
        /*reallocate_cache=*/false);

    const auto stats = kernel::ComputeUTXOStats(
        kernel::CoinStatsHashType::HASH_SERIALIZED,
        &chainstate.CoinsDB(),
        manager.m_blockman);

    BOOST_REQUIRE(stats.has_value());

    BOOST_REQUIRE_EQUAL(stats->nHeight, 110);

    BOOST_REQUIRE(
        stats->hashBlock == tip->GetBlockHash());

    BOOST_REQUIRE(!stats->hashSerialized.IsNull());

    BOOST_REQUIRE_EQUAL(
        stats->nTransactionOutputs, 110U);

    BOOST_REQUIRE_EQUAL(
        tip->m_chain_tx_count, 111U);

    BOOST_REQUIRE(stats->total_amount.has_value());

    BOOST_REQUIRE_EQUAL(
        *stats->total_amount, 110 * 10 * COIN);

    std::cout
        << "DENZUVE_SNAPSHOT_HEIGHT="
        << stats->nHeight << std::endl
        << "DENZUVE_SNAPSHOT_BLOCKHASH="
        << stats->hashBlock.GetHex() << std::endl
        << "DENZUVE_SNAPSHOT_UTXO_HASH="
        << stats->hashSerialized.GetHex() << std::endl
        << "DENZUVE_SNAPSHOT_CHAIN_TX_COUNT="
        << tip->m_chain_tx_count << std::endl
        << "DENZUVE_SNAPSHOT_OUTPUT_COUNT="
        << stats->nTransactionOutputs << std::endl
        << "DENZUVE_SNAPSHOT_TOTAL_BASE_UNITS="
        << *stats->total_amount << std::endl;

    std::cout
        << "DENZUVE_NATIVE_SNAPSHOT_REFERENCE_COMPLETE"
        << std::endl;
}

BOOST_AUTO_TEST_SUITE_END()
