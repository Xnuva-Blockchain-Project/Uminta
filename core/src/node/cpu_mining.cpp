// SPDX-License-Identifier: MIT
#include <node/cpu_mining.h>
#include <chain.h>
#include <chain_identity_security.h>
#include <chainparams.h>
#include <consensus/merkle.h>
#include <consensus/founding_producer.h>
#include <kernel/regtest_genesis_vector.h>
#include <node/miner.h>
#include <node/context.h>
#include <net.h>
#include <common/args.h>
#include <util/time.h>
#include <pow.h>
#include <random.h>
#include <rpc/blockchain.h>
#include <script/script.h>
#include <consensus/pow/pow_algorithm.h>
#include <crypto/pow/randomx.h>
#include <util/chaintype.h>
#include <util/signalinterrupt.h>
#include <validation.h>
#include <xnuva/mining/engine.h>
#include <xnuva/resilience/controller.h>
#include <atomic>
#include <chrono>
#include <stdexcept>
#include <thread>
#include <vector>

namespace node {
namespace {
using namespace xnuva::mining;
using namespace std::chrono_literals;
using xnuva::consensus_pow::PoWAlgorithm;
using Clock = std::chrono::steady_clock;
const uint256 REGTEST_GENESIS{xnuva::founding::regtest::BLOCK_ID};


// No policy change to consensus; this is a local safety interlock.
// Never hold cs_main while checking the connection manager.
bool MiningReady(NodeContext& node)
{
    if (!node.chainman || !node.args || node.chainman->m_interrupt ||
        node.exit_status.load()!=EXIT_SUCCESS ||
        (node.shutdown_signal && *node.shutdown_signal)) return false;
    auto& chain=*node.chainman;
    const auto type=chain.GetParams().GetChainType();
    if (type==ChainType::REGTEST)
        return chain.GetConsensus().hashGenesisBlock==REGTEST_GENESIS &&
            xnuva::founding::OperationalRegtestPolicy(chain.GetConsensus()).has_value();
    // Use the independently approved Uminta identity, never a donor genesis.
    // Production creation remains explicitly held until that policy is set.
    const auto main_genesis = uint256::FromHex(xnuva::security::MAINNET_CHAIN_IDENTITY_POLICY.genesis_hash);
    if (type!=ChainType::MAIN ||
        !xnuva::security::MAINNET_CHAIN_IDENTITY_POLICY.production_block_creation_enabled ||
        !main_genesis || main_genesis->IsNull() || chain.GetConsensus().hashGenesisBlock!=*main_genesis ||
        !node.args->GetBoolArg("-enablemainnetmining",false) ||
        !node.connman ||
        !node.connman->GetNetworkActive() ||
        node.connman->GetNodeCount(ConnectionDirection::Both)==0) return false;
    LOCK(cs_main);
    const auto* tip=chain.ActiveChain().Tip();
    const bool loading=chain.m_blockman.LoadingBlocks();
    if (xnuva::security::MAINNET_CHAIN_IDENTITY_POLICY.buried_anchor_height == 0) {
        if (loading || !tip || tip != chain.m_best_header || !tip->phashBlock) return false;
        const auto record=chain.ActiveChainstate().CoinsTip().GetIssuanceAt(tip->GetBlockHash());
        return xnuva::security::CanCreateFoundingBlock(
            xnuva::security::MAINNET_CHAIN_IDENTITY_POLICY,
            chain.GetConsensus().hashGenesisBlock, tip, chain.m_best_header, record,
            loading, tip->nHeight != 0 && chain.IsInitialBlockDownload(),
            /*has_peer=*/true, /*opted_in=*/true, GetTime());
    }
    // Normal mining readiness uses the reusable local policy.
    // No telemetry signal participates in this permission.
    namespace resilience = xnuva::resilience;
    resilience::Snapshot snapshot;
    snapshot.connected = true; // existing connectivity interlock passed
    snapshot.loading = loading;
    snapshot.scripts_valid = tip && tip->IsValid(BLOCK_VALID_SCRIPTS);
    snapshot.active_tip_is_best_header = tip && tip == chain.m_best_header;
    snapshot.fresh_tip = tip && tip->GetBlockTime() >= GetTime()-2*60*60;
    // Preserve the original IBD query short-circuit.
    if (!loading && snapshot.active_tip_is_best_header && snapshot.fresh_tip) {
        snapshot.initial_download = chain.IsInitialBlockDownload();
        snapshot.chain_identity_valid = xnuva::security::CanCreateProductionBlock(
            xnuva::security::MAINNET_CHAIN_IDENTITY_POLICY, tip,
            snapshot.initial_download, /*has_peer=*/true);
    }
    // Readiness query only; actual parent is checked by acquire/submit.
    snapshot.template_matches_current_parent = true;
    const bool normal_ready = resilience::may_hash(
        resilience::decide(resilience::Intent::mine, snapshot));
    // Retain the existing explicit exact-parent emergency policy; never
    // manufacture shared live corroboration from a connected peer count.
    return normal_ready || xnuva::security::CanRecoverStaleTip(
        xnuva::security::MAINNET_CHAIN_IDENTITY_POLICY,
        xnuva::security::MAINNET_STALE_TIP_RECOVERY, tip, chain.m_best_header,
        loading, /*has_peer=*/true,
        node.args->GetBoolArg("-recoverstalemainnettip",false), GetTime());
}

struct Candidate final : Work {
    CBlock block;
    std::optional<uint256> seed;
    Clock::time_point created;
};

class NativeAdapter final : public Adapter {
    ChainstateManager& chain;
    NodeContext& context;
    CScript reward;
    unsigned threads;
    std::shared_ptr<const Candidate> current;
    std::optional<uint256> dataset_seed;
    std::unique_ptr<xnuva::pow::RandomXFullHasher> dataset;
    std::atomic<CAmount> accepted_rewards{0};
public:
    NativeAdapter(NodeContext& node, const CScript& script, unsigned count)
        : chain(*node.chainman), context(node),
          reward(script), threads(count) {}

    CAmount rewards() const { return accepted_rewards.load(); }

    std::shared_ptr<const Work> acquire(std::optional<std::string> exhausted, std::stop_token stop) override
    {
        if (stop.stop_requested() || !MiningReady(context)) return {};
        {
            LOCK(cs_main);
            auto* tip=chain.ActiveChain().Tip();
            if (!tip) return {};
            if (current && current->block.hashPrevBlock==tip->GetBlockHash() &&
                (!exhausted || *exhausted!=current->id) && Clock::now()-current->created<10s)
                return current;
        }
        current.reset();
        BlockAssembler::Options options;
        options.coinbase_output_script=reward;
        options.include_dummy_extranonce=true;
        // MiningReady checked the live connection manager outside cs_main.
        // Supply the same peer interlock required by the block assembler.
        options.has_mining_peer=[node=&context] {
            return node->connman && node->connman->GetNetworkActive() &&
                node->connman->GetNodeCount(ConnectionDirection::Both)>0;
        };
        options.allow_stale_tip_recovery=context.args->GetBoolArg("-recoverstalemainnettip",false);
        options.allow_founding_bootstrap=context.args->GetBoolArg("-enablemainnetmining",false);
        ApplyArgsManOptions(*context.args,options);
        auto t=BlockAssembler{chain.ActiveChainstate(),context.mempool.get(),options}.CreateNewBlock();
        if (!t || stop.stop_requested() || chain.m_interrupt) return {};
        auto next=std::make_shared<Candidate>();
        next->block=t->block;
        {
            LOCK(cs_main);
            auto* tip=chain.ActiveChain().Tip();
            if (!tip || tip->GetBlockHash()!=next->block.hashPrevBlock) return {};
            auto algorithm=xnuva::consensus_pow::SelectPoWAlgorithm(tip->nHeight+1,chain.GetConsensus());
            if (!algorithm) throw std::runtime_error("invalid mining algorithm");
            next->algorithm=*algorithm==PoWAlgorithm::RandomX?"RandomX V2":"Scrypt";
            if (*algorithm==PoWAlgorithm::RandomX) {
                auto height=xnuva::consensus_pow::RandomXSeedHeight(tip->nHeight+1,chain.GetConsensus());
                if (!height || *height>tip->nHeight) throw std::runtime_error("invalid seed height");
                auto* seed=tip->GetAncestor(static_cast<int>(*height));
                if (!seed || !seed->IsValid(BLOCK_VALID_TREE)) throw std::runtime_error("invalid seed ancestor");
                next->seed=seed->GetBlockHash();
            }
        }
        // Change the coinbase extranonce for every new nonce search space.
        auto random=GetRandHash();
        CMutableTransaction coinbase{*next->block.vtx.at(0)};
        coinbase.vin.at(0).scriptSig << std::vector<unsigned char>(random.begin(),random.end());
        next->block.vtx[0]=MakeTransactionRef(std::move(coinbase));
        next->block.hashMerkleRoot=BlockMerkleRoot(next->block);
        next->block.nNonce=0;
        next->block.fChecked=false;
        next->block.m_checked_merkle_root=false;
        next->block.m_checked_witness_commitment=false;
        next->id=next->block.GetHash().GetHex();
        if (next->seed!=dataset_seed) {
            dataset.reset();
            dataset_seed.reset();
            if (next->seed) {
                const std::span<const unsigned char> bytes{next->seed->data(),next->seed->size()};
                try {
                    dataset=std::make_unique<xnuva::pow::RandomXFullHasher>(std::as_bytes(bytes),threads,stop);
                } catch (const xnuva::pow::MiningPreparationCancelled&) {
                    if (stop.stop_requested()) return {};
                    throw;
                }
                dataset_seed=next->seed;
            }
        }
        if (stop.stop_requested() || !MiningReady(context)) return {};
        {
            LOCK(cs_main);
            const auto* tip=chain.ActiveChain().Tip();
            // Preparation can take time. Never publish a known stale job.
            if (!tip || tip->GetBlockHash()!=next->block.hashPrevBlock) return {};
        }
        next->created=Clock::now();
        current=next;
        return next;
    }

    bool hash(const Work& work,std::uint32_t nonce,unsigned worker,std::stop_token stop) override
    {
        if (stop.stop_requested() || chain.m_interrupt) return false;
        const auto& job=static_cast<const Candidate&>(work);
        CBlockHeader header=static_cast<const CBlockHeader&>(job.block);
        header.nNonce=nonce;
        auto proof=job.seed?dataset->HashHeaderForWorker(worker,header):header.GetPoWHash();
        return CheckProofOfWork(proof,header.nBits,chain.GetConsensus());
    }

    Submission submit(const Work& work,std::uint32_t nonce,std::stop_token stop) override
    {
        const auto& job=static_cast<const Candidate&>(work);
        CBlock block=job.block;
        block.nNonce=nonce;
        if (stop.stop_requested() || !MiningReady(context)) return Submission::stale;
        {
            LOCK(cs_main);
            auto* tip=chain.ActiveChain().Tip();
            if (!tip || tip->GetBlockHash()!=block.hashPrevBlock) return Submission::stale;
        }
        auto proof=job.seed?xnuva::pow::RandomXHeaderHashV2(block,*job.seed):block.GetPoWHash();
        if (!CheckProofOfWork(proof,block.nBits,chain.GetConsensus()))
            throw std::runtime_error("local proof mismatch");
        if (stop.stop_requested() || !MiningReady(context)) return Submission::stale;
        const auto id=block.GetHash();
        // The mandatory developer output is not a miner wallet reward.
        const CAmount coinbase_value=block.vtx.at(0)->vout.at(0).nValue;
        const auto admission_guard=[this,stop] {
            return !stop.stop_requested() && context.exit_status.load()==EXIT_SUCCESS &&
                !(context.shutdown_signal && *context.shutdown_signal);
        };
        if (!chain.ProcessNewBlock(std::make_shared<const CBlock>(std::move(block)),true,true,nullptr,{},admission_guard))
            return Submission::rejected;
        LOCK(cs_main);
        auto* tip=chain.ActiveChain().Tip();
        if (!tip || tip->GetBlockHash()!=id) return Submission::stale;
        accepted_rewards.fetch_add(coinbase_value);
        return Submission::accepted;
    }
};
}

bool CpuMiningReady(NodeContext& node) { return MiningReady(node); }

std::optional<CpuMiningNetworkStatus> GetCpuMiningNetworkStatus(NodeContext& node)
{
    if (!node.chainman) return std::nullopt;
    TRY_LOCK(cs_main, lock);
    if (!lock) return std::nullopt;
    const auto* tip=node.chainman->ActiveChain().Tip();
    if (!tip) return std::nullopt;
    const auto policy=xnuva::founding::OperationalRegtestPolicy(node.chainman->GetConsensus());
    const auto record=node.chainman->ActiveChainstate().CoinsTip().GetIssuanceAt(tip->GetBlockHash());
    if (!policy || !record) return std::nullopt;
    const auto plan=xnuva::founding::PlanReward(policy->reward.limits,record->issued,tip->nHeight+1,xnuva::founding::ProofKind::Work,0);
    if (!plan) return std::nullopt;
    auto* work_tip=tip;
    while (work_tip->pprev && xnuva::founding::DeclaresStake(work_tip->nVersion)) work_tip=work_tip->pprev;
    const auto algorithm=xnuva::consensus_pow::SelectPoWAlgorithm(tip->nHeight+1,node.chainman->GetConsensus());
    if (!algorithm) return std::nullopt;
    return CpuMiningNetworkStatus{tip->nHeight, GetDifficulty(*work_tip),plan->public_amount,
        *algorithm==PoWAlgorithm::RandomX?"RandomX V2":"Scrypt"};
}

struct CpuMiningSession::Impl {
    std::shared_ptr<NativeAdapter> adapter;
    Engine engine;
    std::jthread stopper;
    std::atomic<bool> stopping{false};
    std::atomic<bool> finished{false};
};

CpuMiningSession::CpuMiningSession(NodeContext& node,const CScript& reward,unsigned threads)
    : m_impl(std::make_unique<Impl>())
{
    if (!MiningReady(node) || reward.empty() || threads<1 || threads>16)
        throw std::runtime_error("CPU mining requires a qualified network, ready node and reward destination");
    m_impl->adapter=std::make_shared<NativeAdapter>(node,reward,threads);
    m_impl->engine.start(m_impl->adapter,{threads,32,250ms});
}
CpuMiningSession::~CpuMiningSession()
{
    if (m_impl->stopper.joinable()) m_impl->stopper.join();
    else m_impl->engine.stop();
}
void CpuMiningSession::requestStop()
{
    if (m_impl->stopping.exchange(true)) return;
    auto* p=m_impl.get();
    try {
        p->stopper=std::jthread([p]{
            p->engine.stop();
            p->finished.store(true);
        });
    } catch (...) {
        p->stopping.store(false);
        throw;
    }
}
CpuMiningStatus CpuMiningSession::status() const
{
    auto s=m_impl->engine.status();
    CpuMiningStatus result;
    switch(s.state) {
        case State::stopped: result.state="Stopped"; break;
        case State::starting: result.state="Preparing"; break;
        case State::waiting: result.state="Waiting"; break;
        case State::hashing: result.state="Mining"; break;
        case State::faulted: result.state="Mining error"; break;
    }
    result.algorithm=s.algorithm;
    result.hashes=s.hashes;
    result.accepted=s.accepted;
    result.rejected=s.rejected;
    result.stale=s.stale;
    result.accepted_rewards=m_impl->adapter->rewards();
    result.hashes_per_second=s.hashes_per_second;
    result.stopping=m_impl->stopping.load();
    result.finished=m_impl->finished.load() || s.state==State::faulted;
    return result;
}
}
