// SPDX-License-Identifier: MIT
#include <consensus/founding_hybrid_coins.h>
#include <consensus/founding_producer.h>
#ifdef XNUVA_ENABLE_QUANTUMSHIELD
#include <node/profundus_adapter.h>
#endif
#include <consensus/consensus.h>
#include <consensus/tx_check.h>
#include <consensus/tx_verify.h>
#include <consensus/validation.h>
#include <script/interpreter.h>
#include <algorithm>
#include <limits>

namespace xnuva::founding {
namespace {
bool SameCoin(const Coin& a, const Coin& b)
{
    return a.out == b.out && a.nHeight == b.nHeight &&
        a.fCoinBase == b.fCoinBase && a.stake_eligible == b.stake_eligible;
}
bool Shape(const CBlock& block, int height)
{
    if (height <= 0 || block.vtx.empty()) return false;
    for (size_t i=0; i<block.vtx.size(); ++i) {
        if (!block.vtx[i] || block.vtx[i]->IsCoinBase() != (i==0)) return false;
        TxValidationState state;
        if (!CheckTransaction(*block.vtx[i],state)) return false;
    }
    const auto expect=CScript()<<height;
    const auto& cb=block.vtx[0]->vin[0].scriptSig;
    return cb.size()>=expect.size() && std::equal(expect.begin(),expect.end(),cb.begin()) &&
        GetBlockWeight(block)<=MAX_BLOCK_WEIGHT && CheckFoundingWitness(block) &&
        (!DeclaresStake(block.nVersion) || block.vtx.size()>=2);
}
bool NoRewardSpend(const CBlock& block)
{
    // Rewards are installed only after proof/fee accounting. Do not allow
    // same-block spends of either producer transaction in this candidate.
    const auto cb=block.vtx[0]->GetHash();
    const bool stake=DeclaresStake(block.nVersion);
    for (size_t i=1;i<block.vtx.size();++i) {
        for (const auto& in:block.vtx[i]->vin) {
            if (in.prevout.hash==cb || (stake && in.prevout.hash==block.vtx[1]->GetHash()))
                return false;
        }
    }
    return true;
}
using Provenance = std::vector<std::vector<CAmount>>;
std::optional<Provenance> OutputProvenance(const CBlock& block,const CBlockUndo& undo,
    const HybridCandidate& checked)
{
    if (undo.vtxundo.size()+1!=block.vtx.size() ||
        checked.reward_tx_index>=block.vtx.size()) return {};
    Provenance result(block.vtx.size());
    for (size_t i=0;i<block.vtx.size();++i) {
        const auto& tx=*block.vtx[i];
        if (i && undo.vtxundo[i-1].vprevout.size()!=tx.vin.size()) return {};
        if (i==checked.reward_tx_index) result[i]=checked.eligibility;
        else if (i==0) result[i].resize(tx.vout.size(),0);
        else {
            const auto transfer=TransferEligibility(tx,undo.vtxundo[i-1].vprevout);
            if (!transfer) return {};
            result[i]=transfer->outputs;
        }
        if (result[i].size()!=tx.vout.size()) return {};
    }
    return result;
}
std::optional<Provenance> RecoverProvenance(const HybridPolicy& policy,
    const Consensus::Params& params,CBlockIndex& parent,CCoinsViewCache& view,
    const CBlock& block,const CBlockUndo& undo,std::span<const unsigned char> signature)
{
    if (!parent.phashBlock || parent.nHeight<0 || parent.nHeight==std::numeric_limits<int>::max() ||
        !Shape(block,parent.nHeight+1) || !NoRewardSpend(block) ||
        undo.vtxundo.size()+1!=block.vtx.size()) return {};
    const auto record=view.GetIssuanceAt(block.GetHash());
    if (!record) return {};
    // The parent kernel was consumed in the original connection. Restore
    // it only in a disposable view from authenticated block undo.
    CCoinsViewCache prior(&view);
    prior.SetBestBlock(parent.GetBlockHash());
    if (DeclaresStake(block.nVersion)) {
        if (block.vtx[1]->vin.size()!=1 || undo.vtxundo[0].vprevout.size()!=1) return {};
        const auto& coin=undo.vtxundo[0].vprevout[0];
        if (coin.IsSpent() || !coin.ValidStakeEligibility()) return {};
        prior.AddCoin(block.vtx[1]->vin[0].prevout,Coin{coin},true);
    }
    const auto checked=CheckHybridCandidate(policy,params,parent,prior,block,undo,signature);
    if (!checked || checked->record!=*record) return {};
    return OutputProvenance(block,undo,*checked);
}
} // namespace

std::optional<CBlockUndo> ConnectHybridCoins(const HybridPolicy& policy,
    const Consensus::Params& params,CBlockIndex& parent,CCoinsViewCache& view,
    const CBlock& block,std::span<const unsigned char> signature,script_verify_flags flags,bool template_only,HybridProofFailure* failure)
{
    AssertLockHeld(cs_main);
    if (failure) *failure=HybridProofFailure::Unclassified;
    // Adaptive production cannot silently inherit the laboratory policy.
    if (params.founding_adaptive && !xnuva::founding::FoundingHybridPolicy(params)) return {};
#ifndef XNUVA_ENABLE_QUANTUMSHIELD
    if (params.founding_adaptive || params.founding_shield) return {};
#endif
    if (parent.nHeight<0 || parent.nHeight==std::numeric_limits<int>::max() ||
        !parent.phashBlock || view.GetBestBlock()!=parent.GetBlockHash()) return {};
    const int height=parent.nHeight+1;
    // Older scoped fixtures supplied a detached signature externally. Native
    // framed blocks include it in serialized weight; do not count it twice.
    if (!block.stake_signature.empty() && (signature.size()!=block.stake_signature.size() ||
        !std::equal(signature.begin(),signature.end(),StoredStakeSignature(block).begin()))) return {};
    if (!Shape(block,height) || !NoRewardSpend(block)) return {};
    const bool protected_stake=DeclaresStake(block.nVersion) &&
        block.vtx[1]->vout.size()>=3 &&
        IsProtectedStakeScript(block.vtx[1]->vout[1].scriptPubKey);
    const auto signature_limit=protected_stake?PROTECTED_STAKE_WITNESS_BYTES:size_t{72};
    if (signature.size()>signature_limit ||
        (protected_stake && (block.stake_signature.empty() ||
                             signature.size()!=PROTECTED_STAKE_WITNESS_BYTES)) ||
        GetBlockWeight(block)+(block.stake_signature.empty()?signature.size()*4:0)>MAX_BLOCK_WEIGHT) return {};
    CBlockIndex candidate(block);
    candidate.nHeight=height;
    candidate.pprev=&parent;
    const auto mtp=parent.GetMedianTimePast();
    const bool stake=DeclaresStake(block.nVersion);
    // Stage all spends and ordinary outputs on a disposable native cache.
    // Failed signatures/proofs/accounting never flush a partial transition.
    CCoinsViewCache staged(&view);
    CBlockUndo undo;
#ifdef XNUVA_ENABLE_QUANTUMSHIELD
    // Preserve the qualified verifier and its existing wire/domain bytes.
    const auto rules=profundus::core_adapter::NativeShieldBudget(params.founding_shield);
    if (!rules) {
        if (failure) *failure=HybridProofFailure::LocalProvider;
        return {};
    }
    profundus::core_adapter::CandidateBlockSession shield(
        rules->cost_per_protected_input,
        // Reserve one logical protected authorization for the separately
        // verified header; the coinstake consumes another input charge.
        rules->limit-(protected_stake?rules->cost_per_protected_input:0),
        profundus::validation::LabEncoding::regtest_v2);
    profundus::core_adapter::CandidateQueue shield_queue(2,0);
#endif
    undo.vtxundo.reserve(block.vtx.size()-1);
    int64_t sigops=0;
    for (size_t i=0;i<block.vtx.size();++i) {
        const auto& tx=*block.vtx[i];
        if (!IsFinalTx(tx,height,mtp)) return {};
        for (size_t j=0;j<tx.vout.size();++j)
            if (view.HaveCoin(COutPoint(tx.GetHash(),j)) ||
                staged.HaveCoin(COutPoint(tx.GetHash(),j))) return {};
        if (i==0) {
            sigops+=GetTransactionSigOpCost(tx,staged,flags);
            if (sigops>MAX_BLOCK_SIGOPS_COST) return {};
            continue;
        }
        const bool coinstake=stake && i==1;
        if (!staged.HaveInputs(tx)) return {};
        if (coinstake && tx.vin.size()!=1) return {};
        if (!coinstake) {
            TxValidationState state;
            CAmount fees=0;
            if (!Consensus::CheckTxInputs(tx,state,staged,height,fees)) return {};
        }
        std::vector<int> heights;
        std::vector<CTxOut> outputs;
        CTxUndo txundo;
        for (const auto& in:tx.vin) {
            const auto coin=staged.GetCoin(in.prevout);
            if (!coin || !coin->ValidStakeEligibility() ||
                coin->nHeight>static_cast<uint32_t>(height) ||
                (coin->IsCoinBase() && height-int64_t{coin->nHeight}<COINBASE_MATURITY)) return {};
            heights.push_back(coin->nHeight);
            outputs.push_back(coin->out);
            txundo.vprevout.push_back(*coin);
        }
        if (!SequenceLocks(tx,LOCKTIME_VERIFY_SEQUENCE,heights,candidate)) return {};
        sigops+=GetTransactionSigOpCost(tx,staged,flags);
        if (sigops>MAX_BLOCK_SIGOPS_COST) return {};
        // Never permit the reserved experimental witness encoding to pass
        // merely because the inherited interpreter treats v2 as unknown.
#ifdef XNUVA_ENABLE_QUANTUMSHIELD
        const auto protected_result=shield.CheckNext(tx,staged,params.hashGenesisBlock,
            true,nullptr,nullptr,&shield_queue);
        const auto disposition=profundus::core_adapter::ClassifyCandidate(protected_result.result);
        if (disposition!=profundus::core_adapter::CandidateDisposition::continue_legacy) {
            if (failure) *failure=disposition==profundus::core_adapter::CandidateDisposition::reject_candidate?
                HybridProofFailure::InvalidAuthorization:HybridProofFailure::LocalProvider;
            return {};
        }
#else
        for (const auto& previous:outputs) {
            const auto& script=previous.scriptPubKey;
            if (script.size()==34 && script[0]==OP_2 && script[1]==32) return {};
        }
#endif
        PrecomputedTransactionData data;
        data.Init(tx,std::move(outputs),true);
        for (size_t j=0;j<tx.vin.size();++j) {
            const auto& coin=txundo.vprevout[j];
            if (!VerifyScript(tx.vin[j].scriptSig,coin.out.scriptPubKey,&tx.vin[j].scriptWitness,
                flags,TransactionSignatureChecker(&tx,j,coin.out.nValue,data,MissingDataBehavior::FAIL))) return {};
        }
        for (const auto& in:tx.vin) if (!staged.SpendCoin(in.prevout)) return {};
        if (!coinstake) {
            const auto transfer=TransferEligibility(tx,txundo.vprevout);
            if (!transfer) return {};
            AddCoins(staged,tx,height,false,transfer->outputs);
        }
        undo.vtxundo.push_back(std::move(txundo));
    }
    if (template_only) {
        // Pre-solve work template check: NEVER stage a proof record or flush
        // unmined UTXOs. Real connection always authenticates RandomX below.
        if (stake || !signature.empty()) return {};
        const auto issuance=view.GetIssuanceAt(parent.GetBlockHash());
        if (!issuance || !issuance->hybrid.Tracked()) return {};
        const auto bits=NextHybridBits(policy,*issuance,HybridProof::Work);
        if (!bits || block.nBits!=*bits || !AccountWorkBlock(policy.reward,*issuance,block,height,undo)) return {};
        return undo;
    }
    const auto verified=CheckHybridCandidate(policy,params,parent,view,block,undo,signature,failure);
    if (!verified || !staged.StageIssuance(verified->record)) return {};
    // Only the authenticated reward can originate new eligible value.
    AddCoins(staged,*block.vtx[verified->reward_tx_index],height,false,verified->eligibility);
    staged.SetBestBlock(verified->record.block);
    staged.Flush();
    return undo;
}

bool DisconnectHybridCoins(const HybridPolicy& policy,const Consensus::Params& params,
    CBlockIndex& parent,CCoinsViewCache& view,const CBlock& block,
    const CBlockUndo& undo,std::span<const unsigned char> signature)
{
    AssertLockHeld(cs_main);
    if (view.GetBestBlock()!=block.GetHash()) return false;
    const auto provenance=RecoverProvenance(policy,params,parent,view,block,undo,signature);
    if (!provenance) return false;
    CCoinsViewCache staged(&view);
    for (size_t i=block.vtx.size();i-- >0;) {
        const auto& tx=*block.vtx[i];
        for (size_t j=0;j<tx.vout.size();++j) {
            if (tx.vout[j].scriptPubKey.IsUnspendable()) continue;
            Coin expected{tx.vout[j],parent.nHeight+1,tx.IsCoinBase()};
            expected.stake_eligible=(*provenance)[i][j];
            Coin actual;
            if (!staged.SpendCoin(COutPoint(tx.GetHash(),j),&actual) ||
                !SameCoin(expected,actual)) return false;
        }
        if (i) for (size_t j=0;j<tx.vin.size();++j) {
            const auto& coin=undo.vtxundo[i-1].vprevout[j];
            if (coin.IsSpent() || !coin.nHeight || !coin.ValidStakeEligibility() ||
                staged.HaveCoin(tx.vin[j].prevout)) return false;
            staged.AddCoin(tx.vin[j].prevout,Coin{coin},false);
        }
    }
    staged.SetBestBlock(parent.GetBlockHash());
    staged.Flush();
    return true;
}

bool ReplayHybridCoins(const HybridPolicy& policy,const Consensus::Params& params,
    CBlockIndex& parent,CCoinsViewCache& view,const CBlock& block,
    const CBlockUndo& undo,std::span<const unsigned char> signature)
{
    AssertLockHeld(cs_main);
    if (!parent.phashBlock) return false;
    const auto tip=view.GetBestBlock();
    if (!tip.IsNull() && tip!=parent.GetBlockHash() && tip!=block.GetHash()) return false;
    const auto provenance=RecoverProvenance(policy,params,parent,view,block,undo,signature);
    if (!provenance) return false;
    CCoinsViewCache staged(&view);
    for (size_t i=0;i<block.vtx.size();++i) {
        const auto& tx=*block.vtx[i];
        if (i) for (const auto& in:tx.vin) staged.SpendCoin(in.prevout);
        AddCoins(staged,tx,parent.nHeight+1,true,(*provenance)[i]);
    }
    staged.SetBestBlock(block.GetHash());
    staged.Flush();
    return true;
}
} // namespace xnuva::founding
