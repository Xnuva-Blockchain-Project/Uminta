// Copyright (c) 2009-2010 Satoshi Nakamoto
// Copyright (c) 2009-present The Bitcoin Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <node/miner.h>
#ifdef XNUVA_ENABLE_QUANTUMSHIELD
#include <node/profundus_adapter.h>
#endif
#include <chain_identity_security.h>

#include <chain.h>
#include <chainparams.h>
#include <coins.h>
#include <common/args.h>
#include <consensus/amount.h>
#include <consensus/consensus.h>
#include <consensus/founding_producer.h>
#include <consensus/merkle.h>
#include <consensus/tx_verify.h>
#include <consensus/validation.h>
#include <deploymentstatus.h>
#include <logging.h>
#include <node/context.h>
#include <node/kernel_notifications.h>
#include <policy/feerate.h>
#include <policy/policy.h>
#include <pow.h>
#include <primitives/transaction.h>
#include <util/moneystr.h>
#include <util/signalinterrupt.h>
#include <util/time.h>
#include <validation.h>

#include <algorithm>
#include <utility>
#include <numeric>

namespace node {

int64_t GetMinimumTime(const CBlockIndex* pindexPrev, const int64_t difficulty_adjustment_interval)
{
    int64_t min_time{pindexPrev->GetMedianTimePast() + 1};
    // Height of block to be mined.
    const int height{pindexPrev->nHeight + 1};
    // Account for BIP94 timewarp rule on all networks. This makes future
    // activation safer.
    if (height % difficulty_adjustment_interval == 0) {
        min_time = std::max<int64_t>(min_time, pindexPrev->GetBlockTime() - MAX_TIMEWARP);
    }
    return min_time;
}

int64_t UpdateTime(CBlockHeader* pblock, const Consensus::Params& consensusParams, const CBlockIndex* pindexPrev)
{
    int64_t nOldTime = pblock->nTime;
    int64_t nNewTime{std::max<int64_t>(GetMinimumTime(pindexPrev, consensusParams.DifficultyAdjustmentInterval()),
                                       TicksSinceEpoch<std::chrono::seconds>(NodeClock::now()))};

    if (nOldTime < nNewTime) {
        pblock->nTime = nNewTime;
    }

    // Updating time can change work required on testnet:
    if (consensusParams.fPowAllowMinDifficultyBlocks) {
        pblock->nBits = GetNextWorkRequired(pindexPrev, pblock, consensusParams);
    }

    return nNewTime - nOldTime;
}

void RegenerateCommitments(CBlock& block, ChainstateManager& chainman)
{
    CMutableTransaction tx{*block.vtx.at(0)};
    tx.vout.erase(tx.vout.begin() + GetWitnessCommitmentIndex(block));
    block.vtx.at(0) = MakeTransactionRef(tx);

    const CBlockIndex* prev_block = WITH_LOCK(::cs_main, return chainman.m_blockman.LookupBlockIndex(block.hashPrevBlock));
    chainman.GenerateCoinbaseCommitment(block, prev_block);

    block.hashMerkleRoot = BlockMerkleRoot(block);
}

static BlockAssembler::Options ClampOptions(BlockAssembler::Options options)
{
    // Apply DEFAULT_BLOCK_RESERVED_WEIGHT when the caller left it unset.
    options.block_reserved_weight = std::clamp<size_t>(options.block_reserved_weight.value_or(DEFAULT_BLOCK_RESERVED_WEIGHT), MINIMUM_BLOCK_RESERVED_WEIGHT, MAX_BLOCK_WEIGHT);
    options.coinbase_output_max_additional_sigops = std::clamp<size_t>(options.coinbase_output_max_additional_sigops, 0, MAX_BLOCK_SIGOPS_COST);
    // Limit weight to between block_reserved_weight and MAX_BLOCK_WEIGHT for sanity:
    // block_reserved_weight can safely exceed -blockmaxweight, but the rest of the block template will be empty.
    options.nBlockMaxWeight = std::clamp<size_t>(options.nBlockMaxWeight, *options.block_reserved_weight, MAX_BLOCK_WEIGHT);
    return options;
}

BlockAssembler::BlockAssembler(Chainstate& chainstate, const CTxMemPool* mempool, const Options& options)
    : chainparams{chainstate.m_chainman.GetParams()},
      m_mempool{options.use_mempool ? mempool : nullptr},
      m_chainstate{chainstate},
      m_options{ClampOptions(options)}
{
}

void ApplyArgsManOptions(const ArgsManager& args, BlockAssembler::Options& options)
{
    // Block resource limits
    options.nBlockMaxWeight = args.GetIntArg("-blockmaxweight", options.nBlockMaxWeight);
    if (const auto blockmintxfee{args.GetArg("-blockmintxfee")}) {
        if (const auto parsed{ParseMoney(*blockmintxfee)}) options.blockMinFeeRate = CFeeRate{*parsed};
    }
    options.print_modified_fee = args.GetBoolArg("-printpriority", options.print_modified_fee);
    if (!options.block_reserved_weight) {
        options.block_reserved_weight = args.GetIntArg("-blockreservedweight");
    }
}

void BlockAssembler::resetBlock()
{
    // Reserve space for fixed-size block header, txs count, and coinbase tx.
    nBlockWeight = *Assert(m_options.block_reserved_weight);
    nBlockSigOpsCost = m_options.coinbase_output_max_additional_sigops;
    m_profundus_fixture_work = 0;

    // These counters do not include coinbase tx
    nBlockTx = 0;
    nFees = 0;
}

// Two independently selected outbound network groups must positively report
// the same locally authenticated parent. A group is a diversity heuristic,
// not proof of peer ownership or remote validation.
static bool NativeRecoveryCorroborated(const ChainstateManager& chainman,
                                      const CBlockIndex& tip)
{
    AssertLockHeld(cs_main);
    using Observation=ChainstateManager::FoundingRecoveryObservation;
    const auto eligible=[&](const Observation& obs) {
        return obs.epoch==chainman.m_founding_recovery_epoch &&
            obs.genesis==chainman.GetConsensus().hashGenesisBlock &&
            obs.height==tip.nHeight && obs.parent==tip.GetBlockHash() &&
            SteadyClock::now()<obs.expires && obs.disconnected &&
            !obs.disconnected->load();
    };
    const Observation* first=nullptr;
    for (const auto& entry:chainman.m_founding_recovery_observations) {
        const auto& obs=entry.second;
        if (!eligible(obs)) continue;
        if (!first || !eligible(*first)) first=&obs;
        else if (first->group!=obs.group && eligible(obs) && eligible(*first)) {
            // Disconnect flags never revert on the same connection. The
            // second observation's final live read is a point at which both
            // contributors were live; recheck the first across that read.
            return true;
        }
    }
    return false;
}

bool MainnetMiningReady(Chainstate& chainstate, bool has_peer, bool allow_founding,
                        bool allow_recovery,
                        const std::optional<xnuva::security::RecoveryObservation>& /*legacy_observation*/)
{
    AssertLockHeld(cs_main);
    auto& chainman = chainstate.m_chainman;
    if (chainman.GetParams().GetChainType() != ChainType::MAIN ||
        !has_peer || chainman.m_blockman.LoadingBlocks() ||
        &chainstate != &chainman.CurrentChainstate() ||
        chainman.HistoricalChainstate() != nullptr) return false;
    const auto* tip = chainstate.m_chain.Tip();
    if (!tip || tip != chainman.m_best_header || !tip->phashBlock) return false;
    const auto now = GetTime();
    const auto& identity = xnuva::security::MAINNET_CHAIN_IDENTITY_POLICY;
    const bool ibd = chainman.IsInitialBlockDownload();
    if (identity.buried_anchor_height == 0) {
        if (!allow_founding || !identity.production_block_creation_enabled) return false;
        const auto record = chainstate.CoinsTip().GetIssuanceAt(tip->GetBlockHash());
        if (tip->IsValid(BLOCK_VALID_SCRIPTS) ||
            (tip->nHeight==0 && tip->IsValid(BLOCK_VALID_TRANSACTIONS))) {
            if (!record || !record->WellFormed() || !record->hybrid.Tracked() ||
                record->height!=tip->nHeight || record->block!=tip->GetBlockHash() ||
                (tip->nHeight>0 && (!tip->pprev || !tip->pprev->phashBlock ||
                    record->parent!=tip->pprev->GetBlockHash())) ||
                (tip->nHeight==0 && !record->hybrid.Is(xnuva::founding::HybridProof::Genesis)))
                throw MiningInvariantFailure("Uminta active mining parent issuance invariant failed");
        }
        const bool age_only = ibd && xnuva::security::AgeOnlyInitialDownload(
            tip, chainman.MinimumChainWork(), now, chainman.m_options.max_tip_age.count());
        // Fresh-tip and genesis readiness do not consult recovery evidence.
        const auto ready=[&](bool recovery) {
            return xnuva::security::CanCreateFoundingBlock(
                identity, chainman.GetConsensus().hashGenesisBlock, tip,
                chainman.m_best_header, record, false, tip->nHeight != 0 && ibd,
                has_peer, allow_founding, now, std::nullopt, age_only, recovery);
        };
        if (ready(false)) return true;
        if (!allow_recovery || tip->nChainWork < chainman.MinimumChainWork() ||
            !xnuva::security::FoundingPublicPeersEnabled(chainman.GetParams()) ||
            !ready(true)) return false;
        const bool pending=chainman.m_founding_recovery_validating.load() ||
            (chainman.m_founding_recovery_probe_tip==tip->GetBlockHash() &&
             !chainman.m_founding_recovery_pending.empty() &&
             SteadyClock::now()<chainman.m_founding_recovery_probe_until);
        // Read the exact contributing connection flags at each admission
        // check; a marked-for-disconnect peer cannot supply a quorum even
        // before FinalizeNode erases its observation. Recheck the update
        // interlock across the live quorum decision.
        return !pending && chainman.m_founding_recovery_updates.load()==0 &&
            NativeRecoveryCorroborated(chainman,*tip) &&
            chainman.m_founding_recovery_updates.load()==0;
    }
    // Preserve the separate anchored-chain policy; no new exception for it.
    return (tip->GetBlockTime() >= now - 2 * 60 * 60 &&
        xnuva::security::CanCreateProductionBlock(identity, tip, ibd, has_peer)) ||
        xnuva::security::CanRecoverStaleTip(identity,
            xnuva::security::MAINNET_STALE_TIP_RECOVERY, tip, chainman.m_best_header,
            false, has_peer, allow_recovery, now);
}

std::unique_ptr<CBlockTemplate> BlockAssembler::CreateNewBlock()
{
    const auto time_start{SteadyClock::now()};

    resetBlock();

    pblocktemplate.reset(new CBlockTemplate());
    CBlock* const pblock = &pblocktemplate->block; // pointer for convenience

    // Add dummy coinbase tx as first transaction. It is skipped by the
    // getblocktemplate RPC and mining interface consumers must not use it.
    pblock->vtx.emplace_back();

    // Sample the connection manager before taking cs_main (native peer callback).
    const bool has_peer = chainparams.GetChainType() != ChainType::REGTEST &&
        m_options.has_mining_peer && m_options.has_mining_peer();
    LOCK(::cs_main);
    CBlockIndex* pindexPrev = m_chainstate.m_chain.Tip();
    // Mainnet templates require the independently qualified canonical history.
    // Regtest is deliberately isolated; unresolved networks remain fail-closed.
    if (chainparams.GetChainType() != ChainType::REGTEST) {
        if (!MainnetMiningReady(m_chainstate, has_peer, m_options.allow_founding_bootstrap,
                                m_options.allow_stale_tip_recovery)) {
            throw MiningReadinessUnavailable("Uminta: block production requires independent chain verification");
        }
    }
    assert(pindexPrev != nullptr);
    nHeight = pindexPrev->nHeight + 1;

    pblock->nVersion = m_chainstate.m_chainman.m_versionbitscache.ComputeBlockVersion(pindexPrev, chainparams.GetConsensus());
    // -regtest only: allow overriding block.nVersion with
    // -blockversion=N to test forking scenarios
    if (chainparams.MineBlocksOnDemand()) {
        pblock->nVersion = gArgs.GetIntArg("-blockversion", pblock->nVersion);
    }

    pblock->nTime = TicksSinceEpoch<std::chrono::seconds>(NodeClock::now());
    m_lock_time_cutoff = pindexPrev->GetMedianTimePast();

    if (m_mempool) {
        LOCK(m_mempool->cs);
        m_mempool->StartBlockBuilding();
        addChunks();
        m_mempool->StopBlockBuilding();
    }

    const auto time_1{SteadyClock::now()};

    m_last_block_num_txs = nBlockTx;
    m_last_block_weight = nBlockWeight;

    // Create coinbase transaction.
    CMutableTransaction coinbaseTx;

    // Construct coinbase transaction struct in parallel
    CoinbaseTx& coinbase_tx{pblocktemplate->m_coinbase_tx};
    coinbase_tx.version = coinbaseTx.version;

    coinbaseTx.vin.resize(1);
    coinbaseTx.vin[0].prevout.SetNull();
    coinbaseTx.vin[0].nSequence = CTxIn::MAX_SEQUENCE_NONFINAL; // Make sure timelock is enforced.
    coinbase_tx.sequence = coinbaseTx.vin[0].nSequence;

    const auto policy=xnuva::founding::FoundingHybridPolicy(chainparams.GetConsensus());
    if (!policy) throw std::runtime_error("Uminta founding mining policy unavailable");
    const auto issuance=m_chainstate.CoinsTip().GetIssuanceAt(pindexPrev->GetBlockHash());
    if (!issuance) throw std::runtime_error("Uminta missing mining parent issuance");
    const auto planned=xnuva::founding::BuildWorkReward(policy->reward,*issuance,nHeight,nFees,m_options.coinbase_output_script);
    if (!planned) throw std::runtime_error("Uminta native reward plan unavailable");
    coinbaseTx.vout=planned->vout;
    coinbase_tx.block_reward_remaining=coinbaseTx.vout[0].nValue;
    if (coinbaseTx.vout.size()>1) coinbase_tx.required_outputs.push_back(coinbaseTx.vout[1]);

    // Start the coinbase scriptSig with the block height as required by BIP34.
    // Mining clients are expected to append extra data to this prefix, so
    // increasing its length would reduce the space they can use and may break
    // existing clients.
    coinbaseTx.vin[0].scriptSig = CScript() << nHeight;
    if (m_options.include_dummy_extranonce || nHeight<=16) {
        // For blocks at heights <= 16, the BIP34-encoded height alone is only
        // one byte. Consensus requires coinbase scriptSigs to be at least two
        // bytes long (bad-cb-length), so tests and regtest include a dummy
        // extraNonce (OP_0)
        coinbaseTx.vin[0].scriptSig << OP_0;
    }
    coinbase_tx.script_sig_prefix = coinbaseTx.vin[0].scriptSig;
    Assert(nHeight > 0);
    coinbaseTx.nLockTime = static_cast<uint32_t>(nHeight - 1);
    coinbase_tx.lock_time = coinbaseTx.nLockTime;

    pblock->vtx[0] = MakeTransactionRef(std::move(coinbaseTx));
    m_chainstate.m_chainman.GenerateCoinbaseCommitment(*pblock, pindexPrev);

    const CTransactionRef& final_coinbase{pblock->vtx[0]};
    if (final_coinbase->HasWitness()) {
        const auto& witness_stack{final_coinbase->vin[0].scriptWitness.stack};
        // Consensus requires the coinbase witness stack to have exactly one
        // element of 32 bytes.
        Assert(witness_stack.size() == 1 && witness_stack[0].size() == 32);
        coinbase_tx.witness = uint256(witness_stack[0]);
    }
    if (const int witness_index = GetWitnessCommitmentIndex(*pblock); witness_index != NO_WITNESS_COMMITMENT) {
        Assert(witness_index >= 0 && static_cast<size_t>(witness_index) < final_coinbase->vout.size());
        coinbase_tx.required_outputs.push_back(final_coinbase->vout[witness_index]);
    }

    LogInfo("CreateNewBlock(): block weight: %u txs: %u fees: %ld sigops %d\n", GetBlockWeight(*pblock), nBlockTx, nFees, nBlockSigOpsCost);

    // Fill in header
    pblock->hashPrevBlock  = pindexPrev->GetBlockHash();
    UpdateTime(pblock, chainparams.GetConsensus(), pindexPrev);
    const auto work_bits = xnuva::founding::NextHybridBits(*policy, *issuance, xnuva::founding::HybridProof::Work);
    const auto header_bits = xnuva::founding::NextHeaderWorkBits(*policy, *pindexPrev);
    if (!work_bits || !header_bits || *work_bits != *header_bits)
        throw std::runtime_error("Uminta authenticated work target disagrees with header history");
    pblock->nBits = *work_bits;
    pblock->nNonce         = 0;
    pblock->hashMerkleRoot = BlockMerkleRoot(*pblock);

    if (m_options.test_block_validity || policy || m_chainstate.m_chainman.m_options.profundus_regtest_enforcement) {
        // if nHeight <= 16, and include_dummy_extranonce=false this will fail due to bad-cb-length.
        if (BlockValidationState state{TestBlockValidity(m_chainstate, *pblock, /*check_pow=*/false, /*check_merkle_root=*/false)}; !state.IsValid()) {
            throw std::runtime_error(strprintf("TestBlockValidity failed: %s", state.ToString()));
        }
    }
    const auto time_2{SteadyClock::now()};

    LogDebug(BCLog::BENCH, "CreateNewBlock() chunks: %.2fms, validity: %.2fms (total %.2fms)\n",
             Ticks<MillisecondsDouble>(time_1 - time_start),
             Ticks<MillisecondsDouble>(time_2 - time_1),
             Ticks<MillisecondsDouble>(time_2 - time_start));

    return std::move(pblocktemplate);
}

bool BlockAssembler::TestChunkBlockLimits(FeePerWeight chunk_feerate, int64_t chunk_sigops_cost) const
{
    if (nBlockWeight + chunk_feerate.size >= m_options.nBlockMaxWeight) {
        return false;
    }
    if (nBlockSigOpsCost + chunk_sigops_cost >= MAX_BLOCK_SIGOPS_COST) {
        return false;
    }
    return true;
}

// Perform transaction-level checks before adding to block:
// - transaction finality (locktime)
bool BlockAssembler::TestChunkTransactions(const std::vector<CTxMemPoolEntryRef>& txs) const
{
    for (const auto tx : txs) {
        if (!IsFinalTx(tx.get().GetTx(), nHeight, m_lock_time_cutoff)) {
            return false;
        }
    }
    return true;
}

void BlockAssembler::AddToBlock(const CTxMemPoolEntry& entry)
{
    pblocktemplate->block.vtx.emplace_back(entry.GetSharedTx());
    pblocktemplate->vTxFees.push_back(entry.GetFee());
    pblocktemplate->vTxSigOpsCost.push_back(entry.GetSigOpCost());
    nBlockWeight += entry.GetTxWeight();
    ++nBlockTx;
    nBlockSigOpsCost += entry.GetSigOpCost();
    nFees += entry.GetFee();

    if (m_options.print_modified_fee) {
        LogInfo("fee rate %s txid %s\n",
                  CFeeRate(entry.GetModifiedFee(), entry.GetTxSize()).ToString(),
                  entry.GetTx().GetHash().ToString());
    }
}

void BlockAssembler::addChunks()
{
    // Limit the number of attempts to add transactions to the block when it is
    // close to full; this is just a simple heuristic to finish quickly if the
    // mempool has a lot of entries.
    const int64_t MAX_CONSECUTIVE_FAILURES = 1000;
    constexpr int32_t BLOCK_FULL_ENOUGH_WEIGHT_DELTA = 4000;
    int64_t nConsecutiveFailed = 0;

    std::vector<CTxMemPoolEntry::CTxMemPoolEntryRef> selected_transactions;
    selected_transactions.reserve(MAX_CLUSTER_COUNT_LIMIT);
    FeePerWeight chunk_feerate;

    // This fills selected_transactions
    chunk_feerate = m_mempool->GetBlockBuilderChunk(selected_transactions);
    FeePerVSize chunk_feerate_vsize = ToFeePerVSize(chunk_feerate);

    while (selected_transactions.size() > 0) {
        // Check to see if min fee rate is still respected.
        if (chunk_feerate_vsize << m_options.blockMinFeeRate.GetFeePerVSize()) {
            // Everything else we might consider has a lower feerate
            return;
        }

        int64_t chunk_sig_ops = 0;
        for (const auto& tx : selected_transactions) {
            chunk_sig_ops += tx.get().GetSigOpCost();
        }

        // Count the exact authenticated protected prevouts in the chunk
        // before inclusion, including parents in the mempool. No provider
        // work here; completed templates still undergo full validation.
        std::optional<std::uint64_t> candidate_work{m_profundus_fixture_work};
#ifdef XNUVA_ENABLE_QUANTUMSHIELD
        const auto& shield_params=m_chainstate.m_chainman.GetConsensus();
        if (xnuva::founding::FoundingHybridPolicy(shield_params) ||
            m_chainstate.m_chainman.m_options.profundus_regtest_enforcement) {
            const auto rules=profundus::core_adapter::NativeShieldBudget(shield_params.founding_shield);
            if (!rules || (shield_params.founding_adaptive && !shield_params.founding_shield))
                throw std::runtime_error("Uminta founding Shield budget unavailable");
            CCoinsViewMemPool view(&m_chainstate.CoinsTip(),*m_mempool);
            std::uint64_t count=0;
            bool missing=false;
            for (const auto& entry:selected_transactions) {
                for (const auto& input:entry.get().GetTx().vin) {
                    const auto coin=view.GetCoin(input.prevout);
                    if (!coin || coin->IsSpent()) { missing=true; break; }
                    const auto& script=coin->out.scriptPubKey;
                    if (profundus::validation::protected_script({script.data(),script.size()},
                        profundus::validation::LabEncoding::regtest_v2)) ++count;
                }
                if (missing) break;
            }
            if (missing) candidate_work.reset();
            else candidate_work=profundus::tx::charge(m_profundus_fixture_work,count,
                rules->cost_per_protected_input,rules->limit);
        }
#endif
        // Check to see if this chunk will fit.
        if (!candidate_work || !TestChunkBlockLimits(chunk_feerate, chunk_sig_ops) || !TestChunkTransactions(selected_transactions)) {
            // This chunk won't fit, so we skip it and will try the next best one.
            m_mempool->SkipBuilderChunk();
            ++nConsecutiveFailed;

            if (nConsecutiveFailed > MAX_CONSECUTIVE_FAILURES && nBlockWeight +
                    BLOCK_FULL_ENOUGH_WEIGHT_DELTA > m_options.nBlockMaxWeight) {
                // Give up if we're close to full and haven't succeeded in a while
                return;
            }
        } else {
            m_mempool->IncludeBuilderChunk();
            m_profundus_fixture_work=*candidate_work;

            // This chunk will fit, so add it to the block.
            nConsecutiveFailed = 0;
            for (const auto& tx : selected_transactions) {
                AddToBlock(tx);
            }
            pblocktemplate->m_package_feerates.emplace_back(chunk_feerate_vsize);
        }

        selected_transactions.clear();
        chunk_feerate = m_mempool->GetBlockBuilderChunk(selected_transactions);
        chunk_feerate_vsize = ToFeePerVSize(chunk_feerate);
    }
}

void AddMerkleRootAndCoinbase(CBlock& block, CTransactionRef coinbase, uint32_t version, uint32_t timestamp, uint32_t nonce)
{
    if (block.vtx.size() == 0) {
        block.vtx.emplace_back(coinbase);
    } else {
        block.vtx[0] = coinbase;
    }
    block.nVersion = version;
    block.nTime = timestamp;
    block.nNonce = nonce;
    block.hashMerkleRoot = BlockMerkleRoot(block);

    // Reset cached checks
    block.m_checked_witness_commitment = false;
    block.m_checked_merkle_root = false;
    block.fChecked = false;
}

void InterruptWait(KernelNotifications& kernel_notifications, bool& interrupt_wait)
{
    LOCK(kernel_notifications.m_tip_block_mutex);
    interrupt_wait = true;
    kernel_notifications.m_tip_block_cv.notify_all();
}

std::unique_ptr<CBlockTemplate> WaitAndCreateNewBlock(ChainstateManager& chainman,
                                                      KernelNotifications& kernel_notifications,
                                                      CTxMemPool* mempool,
                                                      const std::unique_ptr<CBlockTemplate>& block_template,
                                                      const BlockWaitOptions& options,
                                                      const BlockAssembler::Options& assemble_options,
                                                      bool& interrupt_wait)
{
    // Delay calculating the current template fees, just in case a new block
    // comes in before the next tick.
    CAmount current_fees = -1;

    // Alternate waiting for a new tip and checking if fees have risen.
    // The latter check is expensive so we only run it once per second.
    const auto wait_start{std::chrono::steady_clock::now()};
    const MillisecondsDouble tick{1000};

    const auto elapsed = [&] {
        return MillisecondsDouble{
            std::chrono::steady_clock::now() - wait_start};
    };
    const bool allow_min_difficulty{chainman.GetParams().GetConsensus().fPowAllowMinDifficultyBlocks};

    do {
        bool tip_changed{false};
        {
            WAIT_LOCK(kernel_notifications.m_tip_block_mutex, lock);
            // Elapsed waiting time must not depend on mock blockchain time.
            // A bounded relative wait also preserves the indefinite timeout.
            const auto remaining = std::max(
                MillisecondsDouble{0}, options.timeout - elapsed());
            const auto wait_duration = std::min(tick, remaining);

            kernel_notifications.m_tip_block_cv.wait_for(lock, wait_duration, [&]() EXCLUSIVE_LOCKS_REQUIRED(kernel_notifications.m_tip_block_mutex) {
                AssertLockHeld(kernel_notifications.m_tip_block_mutex);
                const auto tip_block{kernel_notifications.TipBlock()};
                // We assume tip_block is set, because this is an instance
                // method on BlockTemplate and no template could have been
                // generated before a tip exists.
                tip_changed = Assume(tip_block) && tip_block != block_template->block.hashPrevBlock;
                return tip_changed || chainman.m_interrupt || interrupt_wait;
            });
            if (interrupt_wait) {
                interrupt_wait = false;
                return nullptr;
            }
        }

        if (chainman.m_interrupt) return nullptr;
        // At this point the tip changed, a full tick went by or we reached
        // the deadline.

        // Must release m_tip_block_mutex before locking cs_main, to avoid deadlocks.
        LOCK(::cs_main);

        // On test networks return a minimum difficulty block after 20 minutes
        if (!tip_changed && allow_min_difficulty) {
            const NodeClock::time_point tip_time{std::chrono::seconds{chainman.ActiveChain().Tip()->GetBlockTime()}};
            if (NodeClock::now() > tip_time + 20min) {
                tip_changed = true;
            }
        }

        /**
         * We determine if fees increased compared to the previous template by generating
         * a fresh template. There may be more efficient ways to determine how much
         * (approximate) fees for the next block increased, perhaps more so after
         * Cluster Mempool.
         *
         * We'll also create a new template if the tip changed during this iteration.
         */
        if (options.fee_threshold < MAX_MONEY || tip_changed) {
            auto new_tmpl{BlockAssembler{
                chainman.ActiveChainstate(),
                mempool,
                assemble_options}
                              .CreateNewBlock()};

            // If the tip changed, return the new template regardless of its fees.
            if (tip_changed) return new_tmpl;

            // Calculate the original template total fees if we haven't already
            if (current_fees == -1) {
                current_fees = std::accumulate(block_template->vTxFees.begin(), block_template->vTxFees.end(), CAmount{0});
            }

            // Check if fees increased enough to return the new template
            const CAmount new_fees = std::accumulate(new_tmpl->vTxFees.begin(), new_tmpl->vTxFees.end(), CAmount{0});
            Assume(options.fee_threshold != MAX_MONEY);
            if (new_fees >= current_fees + options.fee_threshold) return new_tmpl;
        }

    } while (elapsed() < options.timeout);

    return nullptr;
}

std::optional<BlockRef> GetTip(ChainstateManager& chainman)
{
    LOCK(::cs_main);
    CBlockIndex* tip{chainman.ActiveChain().Tip()};
    if (!tip) return {};
    return BlockRef{tip->GetBlockHash(), tip->nHeight};
}

bool CooldownIfHeadersAhead(ChainstateManager& chainman, KernelNotifications& kernel_notifications, const BlockRef& last_tip, bool& interrupt_mining)
{
    uint256 last_tip_hash{last_tip.hash};

    while (const std::optional<int> remaining = chainman.BlocksAheadOfTip()) {
        const int cooldown_seconds = std::clamp(*remaining, 3, 20);
        const auto cooldown_deadline{MockableSteadyClock::now() + std::chrono::seconds{cooldown_seconds}};

        {
            WAIT_LOCK(kernel_notifications.m_tip_block_mutex, lock);
            kernel_notifications.m_tip_block_cv.wait_until(lock, cooldown_deadline, [&]() EXCLUSIVE_LOCKS_REQUIRED(kernel_notifications.m_tip_block_mutex) {
                const auto tip_block = kernel_notifications.TipBlock();
                return chainman.m_interrupt || interrupt_mining || (tip_block && *tip_block != last_tip_hash);
            });
            if (chainman.m_interrupt || interrupt_mining) {
                interrupt_mining = false;
                return false;
            }

            // If the tip changed during the wait, extend the deadline
            const auto tip_block = kernel_notifications.TipBlock();
            if (tip_block && *tip_block != last_tip_hash) {
                last_tip_hash = *tip_block;
                continue;
            }
        }

        // No tip change and the cooldown window has expired.
        if (MockableSteadyClock::now() >= cooldown_deadline) break;
    }

    return true;
}

std::optional<BlockRef> WaitTipChanged(ChainstateManager& chainman, KernelNotifications& kernel_notifications, const uint256& current_tip, MillisecondsDouble& timeout, bool& interrupt)
{
    Assume(timeout >= 0ms); // No internal callers should use a negative timeout
    if (timeout < 0ms) timeout = 0ms;
    if (timeout > std::chrono::years{100}) timeout = std::chrono::years{100}; // Upper bound to avoid UB in std::chrono
    auto deadline{std::chrono::steady_clock::now() + timeout};
    {
        WAIT_LOCK(kernel_notifications.m_tip_block_mutex, lock);
        // For callers convenience, wait longer than the provided timeout
        // during startup for the tip to be non-null. That way this function
        // always returns valid tip information when possible and only
        // returns null when shutting down, not when timing out.
        kernel_notifications.m_tip_block_cv.wait(lock, [&]() EXCLUSIVE_LOCKS_REQUIRED(kernel_notifications.m_tip_block_mutex) {
            return kernel_notifications.TipBlock() || chainman.m_interrupt || interrupt;
        });
        if (chainman.m_interrupt || interrupt) {
            interrupt = false;
            return {};
        }
        // At this point TipBlock is set, so continue to wait until it is
        // different then `current_tip` provided by caller.
        kernel_notifications.m_tip_block_cv.wait_until(lock, deadline, [&]() EXCLUSIVE_LOCKS_REQUIRED(kernel_notifications.m_tip_block_mutex) {
            return Assume(kernel_notifications.TipBlock()) != current_tip || chainman.m_interrupt || interrupt;
        });
        if (chainman.m_interrupt || interrupt) {
            interrupt = false;
            return {};
        }
    }

    // Must release m_tip_block_mutex before getTip() locks cs_main, to
    // avoid deadlocks.
    return GetTip(chainman);
}

} // namespace node
