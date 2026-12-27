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
#include <net_processing.h>
#include <common/args.h>
#include <util/time.h>
#include <util/log.h>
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
#include <limits>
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


bool HasMiningPeer(NodeContext& node)
{
    if (!node.connman || !node.peerman || !node.connman->GetNetworkActive()) return false;
    std::vector<NodeId> ids;
    node.connman->ForEachNode([&](CNode* peer) {
        if (!peer->fDisconnect && peer->fSuccessfullyConnected &&
            (peer->IsInboundConn() || peer->IsManualConn() ||
             peer->IsFullOutboundConn() || peer->IsBlockOnlyConn())) ids.push_back(peer->GetId());
    });
    // Never take peer-manager/chain locks inside the connman iterator.
    for (const auto id:ids) {
        CNodeStateStats stats{};
        if (node.peerman->GetNodeStateStats(id,stats) &&
            (stats.their_services & (NODE_NETWORK|NODE_NETWORK_LIMITED))) return true;
    }
    return false;
}

bool MiningReady(NodeContext& node, const std::optional<uint256>& expected_parent = std::nullopt)
{
    if (!node.chainman || !node.args || node.chainman->m_interrupt ||
        node.exit_status.load()!=EXIT_SUCCESS ||
        (node.shutdown_signal && *node.shutdown_signal)) return false;
    auto& chain=*node.chainman;
    const auto type=chain.GetParams().GetChainType();
    if (type==ChainType::REGTEST) {
        LOCK(cs_main);
        const auto* tip=chain.ActiveChain().Tip();
        return (!expected_parent || (tip && tip->GetBlockHash()==*expected_parent)) &&
            chain.GetConsensus().hashGenesisBlock==REGTEST_GENESIS &&
            xnuva::founding::OperationalRegtestPolicy(chain.GetConsensus()).has_value();
    }
    if (type!=ChainType::MAIN || !node.args->GetBoolArg("-enablemainnetmining",false))
        return false;
    const bool has_peer=HasMiningPeer(node);
    const bool recover=node.args->GetBoolArg("-recoverstalemainnettip",true);
    LOCK(cs_main);
    const auto* tip=chain.ActiveChain().Tip();
    return (!expected_parent || (tip && tip->GetBlockHash()==*expected_parent)) &&
        MainnetMiningReady(chain.ActiveChainstate(),has_peer,true,recover);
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
        if (current && (!exhausted || *exhausted!=current->id) &&
            Clock::now()-current->created<10s &&
            MiningReady(context,current->block.hashPrevBlock)) return current;
        current.reset();
        BlockAssembler::Options options;
        options.coinbase_output_script=reward;
        options.include_dummy_extranonce=true;
        // MiningReady checked the live connection manager outside cs_main.
        // Supply the same peer interlock required by the block assembler.
        options.has_mining_peer=[node=&context] {
            return HasMiningPeer(*node);
        };
        options.allow_stale_tip_recovery=context.args->GetBoolArg("-recoverstalemainnettip",true);
        options.allow_founding_bootstrap=context.args->GetBoolArg("-enablemainnetmining",false);
        ApplyArgsManOptions(*context.args,options);
        std::unique_ptr<CBlockTemplate> t;
        try {
            t=BlockAssembler{chain.ActiveChainstate(),context.mempool.get(),options}.CreateNewBlock();
        } catch (const MiningReadinessUnavailable&) {
            // The shared engine waits on no work; genuine errors still fault.
            return {};
        }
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
        // Preparation can take time. Check permission and parent together.
        if (stop.stop_requested() || !MiningReady(context,next->block.hashPrevBlock)) return {};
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
        if (stop.stop_requested() || !MiningReady(context,block.hashPrevBlock)) return Submission::stale;
        auto proof=job.seed?xnuva::pow::RandomXHeaderHashV2(block,*job.seed):block.GetPoWHash();
        if (!CheckProofOfWork(proof,block.nBits,chain.GetConsensus()))
            throw std::runtime_error("local proof mismatch");
        if (stop.stop_requested() || !MiningReady(context,block.hashPrevBlock)) return Submission::stale;
        const auto id=block.GetHash();
        // The mandatory developer output is not a miner wallet reward.
        const CAmount coinbase_value=block.vtx.at(0)->vout.at(0).nValue;
        const bool mainnet=chain.GetParams().GetChainType()==ChainType::MAIN;
        const bool has_peer=mainnet && HasMiningPeer(context);
        const bool recover=mainnet && context.args->GetBoolArg("-recoverstalemainnettip",true);
        const bool enabled=mainnet && context.args->GetBoolArg("-enablemainnetmining",false);
        const auto parent=block.hashPrevBlock;
        // The guard runs under cs_main at the final prepublication decision.
        // No file lease, captured recovery permission or network operation is
        // held across validation. Every invocation reads current native evidence.
        bool revoked=false;
        const auto admission_guard=[this,stop,mainnet,has_peer,recover,enabled,parent,&revoked] {
            const auto still_running=[&] {
                return !stop.stop_requested() && !chain.m_interrupt &&
                    context.exit_status.load()==EXIT_SUCCESS &&
                    !(context.shutdown_signal && *context.shutdown_signal) &&
                    (!mainnet || (enabled && context.connman && context.connman->GetNetworkActive()));
            };
            const auto* tip=chain.ActiveChain().Tip();
            const bool allowed=still_running() && tip && tip->GetBlockHash()==parent &&
                (!mainnet || MainnetMiningReady(chain.ActiveChainstate(),has_peer,true,recover)) &&
                still_running();
            if (!allowed) revoked=true;
            return allowed;
        };
        if (!chain.ProcessNewBlock(std::make_shared<const CBlock>(std::move(block)),true,true,nullptr,{},admission_guard))
            return revoked ? Submission::stale : Submission::rejected;
        LOCK(cs_main);
        auto* tip=chain.ActiveChain().Tip();
        if (!tip || tip->GetBlockHash()!=id) return Submission::stale;
        accepted_rewards.fetch_add(coinbase_value);
        return Submission::accepted;
    }
};
}

bool CpuMiningReady(NodeContext& node)
{
    // A readiness display must not throw across the UI/IPC boundary.
    // The actual session/adapter calls MiningReady directly and faults on
    // an invariant failure instead of classifying it as retryable no-work.
    try { return MiningReady(node); }
    catch (const MiningInvariantFailure&) { return false; }
    catch (const std::runtime_error& e) {
        // Readiness is informational; a metadata read failure must not escape
        // the idle GUI timer. Actual producers still call MiningReady directly.
        LogError("Uminta mining readiness unavailable: %s", e.what());
        return false;
    }
}

std::optional<CpuMiningNetworkStatus> GetCpuMiningNetworkStatus(NodeContext& node)
{
    if (!node.chainman) return std::nullopt;
    TRY_LOCK(cs_main, lock);
    if (!lock) return std::nullopt;
    const auto* tip=node.chainman->ActiveChain().Tip();
    if (!tip) return std::nullopt;
    // Statistics use the same immutable hybrid policy as native block assembly,
    // not the producer readiness gate or a regtest-only policy.
    using namespace xnuva::founding;
    const auto& params=node.chainman->GetConsensus();
    const auto policy=FoundingHybridPolicy(params);
    auto& coins=node.chainman->ActiveChainstate().CoinsTip();
    if (!policy || tip->nHeight==std::numeric_limits<int>::max()) return std::nullopt;
    std::optional<IssuanceRecord> record;
    try {
        record=coins.GetIssuanceAt(tip->GetBlockHash());
        if (coins.GetBestBlock()!=tip->GetBlockHash()) return std::nullopt;
    } catch (const std::runtime_error& e) {
        // Optional display metadata must not escape a Qt timer or cancel a
        // producer session. Native validation and fatal handling are unchanged.
        LogError("Uminta network statistics metadata unavailable: %s", e.what());
        return std::nullopt;
    }
    if (!record || !record->WellFormed() || !record->hybrid.Tracked() ||
        record->block!=tip->GetBlockHash() || record->height!=tip->nHeight) return std::nullopt;
    const int next_height=tip->nHeight+1;
    const auto plan=PlanReward(policy->reward.limits,record->issued,next_height,ProofKind::Work,0);
    const auto work_bits=NextHybridBits(*policy,*record,HybridProof::Work);
    const auto algorithm=xnuva::consensus_pow::SelectPoWAlgorithm(next_height,params);
    if (!plan || !work_bits || !algorithm) return std::nullopt;
    CBlockIndex next_work;
    next_work.nBits=*work_bits;
    const auto stake=PlanReward(policy->reward.limits,record->issued,next_height,ProofKind::Stake,0);
    return CpuMiningNetworkStatus{tip->nHeight, GetDifficulty(next_work),plan->public_amount,
        *algorithm==PoWAlgorithm::RandomX?"RandomX V2":"Scrypt",
        stake ? std::optional<CAmount>{stake->public_amount} : std::nullopt};
}

struct CpuMiningSession::Impl {
    std::shared_ptr<NativeAdapter> adapter;
    Engine engine;
    std::jthread stopper;
    std::atomic<bool> stopping{false};
    std::atomic<bool> finished{false};
};

CpuMiningSession::CpuMiningSession(NodeContext& node,const CScript& reward,unsigned threads,bool wait_for_ready)
    : m_impl(std::make_unique<Impl>())
{
    if (reward.empty() || threads<1 || threads>16)
        throw std::runtime_error("CPU mining requires a valid reward destination and 1-16 threads");
    // Waiting is explicit mainnet intent, not permission to assemble or publish.
    // The native adapter still checks MiningReady at acquisition and admission.
    if (wait_for_ready &&
        (!node.chainman || !node.args || node.chainman->m_interrupt ||
         node.exit_status.load()!=EXIT_SUCCESS ||
         (node.shutdown_signal && *node.shutdown_signal) ||
         node.chainman->GetParams().GetChainType()!=ChainType::MAIN ||
         !node.args->GetBoolArg("-enablemainnetmining",false) ||
         !xnuva::founding::FoundingHybridPolicy(node.chainman->GetConsensus())))
        throw std::runtime_error("Headless mining requires explicit enabled Uminta mainnet intent");
    const bool ready=MiningReady(node); // Invariant failures remain fatal.
    if (!ready && !wait_for_ready)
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
void CpuMiningSession::stopAndWait()
{
    if (m_impl->stopper.joinable()) {
        m_impl->stopper.join();
    } else {
        m_impl->stopping.store(true);
        m_impl->engine.stop();
        m_impl->finished.store(true);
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
