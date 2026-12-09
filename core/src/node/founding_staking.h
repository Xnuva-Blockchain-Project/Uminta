// SPDX-License-Identifier: MIT
#pragma once
#include <chain_identity_security.h>
#include <core_io.h>
#include <mutex>
#include <consensus/founding_hybrid.h>
#include <kernel/chainparams.h>
#include <net.h>
#include <node/context.h>
#include <script/interpreter.h>
#include <util/signalinterrupt.h>
#include <validation.h>

namespace node {
// Local producer readiness only. Never grants consensus validity or bypasses
// admission. Sample peer state before cs_main to preserve lock ordering.
inline std::optional<xnuva::founding::HybridPolicy> ProductionStakingPolicy(NodeContext& node)
{
#ifndef XNUVA_ENABLE_QUANTUMSHIELD
    return {};
#else
    if (!node.chainman || !node.connman ||
        node.exit_status.load()!=EXIT_SUCCESS ||
        (node.shutdown_signal && *node.shutdown_signal) ||
        !node.connman->GetNetworkActive() ||
        node.connman->GetNodeCount(ConnectionDirection::Both)==0) return {};
    auto& manager=*node.chainman;
    const auto& params=manager.GetConsensus();
    const auto& identity=xnuva::security::MAINNET_CHAIN_IDENTITY_POLICY;
    const auto genesis=uint256::FromHex(identity.genesis_hash);
    if (manager.GetParams().GetChainType()!=ChainType::MAIN ||
        !identity.production_block_creation_enabled || !genesis || genesis->IsNull() ||
        params.hashGenesisBlock!=*genesis || !params.founding_adaptive ||
        !params.founding_shield || !params.founding_shield->Valid()) return {};
    const auto policy=xnuva::founding::FoundingHybridPolicy(params);
    if (!policy) return {};
    LOCK(cs_main);
    const auto* tip=manager.ActiveChain().Tip();
    if (manager.m_interrupt || manager.m_blockman.LoadingBlocks() ||
        manager.IsInitialBlockDownload() || !tip || tip!=manager.m_best_header ||
        !tip->IsValid(BLOCK_VALID_SCRIPTS) ||
        !(GetBlockScriptFlags(*tip,manager)&SCRIPT_VERIFY_WITNESS)) return {};
    const auto record=manager.ActiveChainstate().CoinsTip().GetIssuanceAt(tip->GetBlockHash());
    if (!record || !record->WellFormed() || !record->hybrid.Tracked() ||
        record->height!=tip->nHeight || record->block!=tip->GetBlockHash()) return {};
    return policy;
#endif
}
// Shared local submission path. The producer stop token remains effective
// through native admission; a settled block is never retroactively invalidated.
inline bool SubmitFoundingStake(NodeContext& node,const std::string& hex,std::stop_token stop,
    const std::function<bool()>& wallet_guard)
{
    if (!node.chainman || node.exit_status.load()!=EXIT_SUCCESS ||
        (node.shutdown_signal && *node.shutdown_signal) ||
        !stop.stop_possible() || stop.stop_requested() || !wallet_guard || !wallet_guard()) return false;
    std::unique_lock admission(node.local_stake_submission_mutex,std::try_to_lock);
    if (!admission) return false;
    auto& chain=*node.chainman;
    if (chain.GetParams().GetChainType()==ChainType::MAIN) {
        if (!ProductionStakingPolicy(node)) return false;
    } else if (!xnuva::founding::OperationalRegtestPolicy(chain.GetConsensus()) ||
        (node.connman && node.connman->GetNetworkActive())) return false;
    auto block=std::make_shared<CBlock>();
    if (!DecodeHexBlk(*block,hex) || !xnuva::founding::DeclaresStake(block->nVersion)) return false;
    const auto id=block->GetHash();
    {
        LOCK(cs_main);
        if (stop.stop_requested() || chain.m_interrupt || node.exit_status.load()!=EXIT_SUCCESS) return false;
        const auto* tip=chain.ActiveChain().Tip();
        if (!tip || tip->GetBlockHash()!=block->hashPrevBlock) return false;
        chain.UpdateUncommittedBlockStructures(*block,tip);
    }
    const auto admission_guard=[&node,&wallet_guard] {
        return node.exit_status.load()==EXIT_SUCCESS &&
            !(node.shutdown_signal && *node.shutdown_signal) && wallet_guard();
    };
    if (!chain.ProcessNewBlock(block,true,true,nullptr,stop,admission_guard)) return false;
    LOCK(cs_main);
    const auto* accepted=chain.m_blockman.LookupBlockIndex(id);
    return accepted && chain.ActiveChain().Contains(accepted);
}
} // namespace node
