// SPDX-License-Identifier: MIT
#include <consensus/founding_producer.h>
#include <consensus/merkle.h>
#include <consensus/validation.h>
#include <hash.h>
#include <algorithm>
#include <limits>

namespace xnuva::founding {
std::optional<RewardPlan> PlanReward(const IssuanceLimits& limits,
    const Issued& parent,int height,ProofKind proof,CAmount fees)
{
    using namespace xnuva::amount;
    if (height<=0 || !ValidIssued(parent,limits,height-1) ||
        (proof!=ProofKind::Work && proof!=ProofKind::Stake)) return {};
    const auto budget=GrossBlockBudget(limits.ordinary,height);
    const auto df=DevelopmentFee(fees);
    if (!budget || !df) return {};
    const auto at=[&](CAmount gross)->std::optional<RewardPlan> {
        const CAmount ds=gross/DEVELOPMENT_SUBSIDY_DENOMINATOR;
        const auto pub=CheckedAdd(fees-*df,gross-ds,MAX_LIFETIME_ATOMS);
        const auto dev=CheckedAdd(*df,ds,MAX_LIFETIME_ATOMS);
        if (!pub || !dev) return {};
        const auto accounted=AccountOrdinary(limits,parent,height,{proof,fees,*pub,*dev});
        if (!accounted) return {};
        return RewardPlan{gross,*pub,*dev,*accounted};
    };
    auto best=at(0);
    if (!best) return {};
    CAmount lo=0,hi=*budget;
    while (lo<hi) {
        const CAmount mid=lo+(hi-lo+1)/2;
        if (auto plan=at(mid)) {lo=mid;best=std::move(plan);}
        else hi=mid-1;
    }
    return best;
}

std::optional<CMutableTransaction> BuildWorkReward(const WorkRewardPolicy& policy,
    const IssuanceRecord& parent,int height,CAmount fees,const CScript& producer)
{
    if (!policy.Valid() || !parent.WellFormed() ||
        int64_t{height}!=int64_t{parent.height}+1 ||
        producer.empty() || producer.IsUnspendable() ||
        producer==policy.development_script) return {};
    const auto plan=PlanReward(policy.limits,parent.issued,height,ProofKind::Work,fees);
    if (!plan) return {};
    CMutableTransaction tx;
    tx.vin.resize(1);
    tx.vin[0].prevout.SetNull();
    tx.vin[0].scriptSig=CScript()<<height<<OP_0;
    tx.vout.emplace_back(plan->public_amount,producer);
    if (plan->development_amount) tx.vout.emplace_back(plan->development_amount,policy.development_script);
    return tx;
}

std::optional<CMutableTransaction> BuildStakeReward(const WorkRewardPolicy& policy,
    const IssuanceRecord& parent,const CBlockHeader& header,int height,
    CAmount fees,const COutPoint& kernel,const Coin& principal,const CScript& producer)
{
    using namespace xnuva::amount;
    if (!policy.Valid() || !parent.WellFormed() || !DeclaresStake(header.nVersion) ||
        header.hashPrevBlock!=parent.block || int64_t{height}!=int64_t{parent.height}+1 ||
        kernel.IsNull() || principal.IsSpent() || !principal.ValidStakeEligibility() ||
        principal.stake_eligible<MINIMUM_STAKE_ATOMS ||
        int64_t{height}-principal.nHeight<STAKE_MATURITY_BLOCKS ||
        principal.out.scriptPubKey==policy.development_script ||
        producer.empty() || producer.IsUnspendable() || producer==policy.development_script) return {};
    const auto plan=PlanReward(policy.limits,parent.issued,height,ProofKind::Stake,fees);
    if (!plan) return {};
    const auto total=CheckedAdd(plan->public_amount,plan->development_amount,MAX_LIFETIME_ATOMS);
    if (!total || !CheckedAdd(*total,principal.out.nValue,MAX_LIFETIME_ATOMS)) return {};
    CMutableTransaction tx;
    tx.vin.resize(1);
    tx.vin[0].prevout=kernel;
    tx.vout.emplace_back(0,StakeMarker(header,height));
    tx.vout.push_back(principal.out);
    tx.vout.emplace_back(plan->public_amount,producer);
    if (plan->development_amount) tx.vout.emplace_back(plan->development_amount,policy.development_script);
    return tx;
}

bool CheckFoundingWitness(const CBlock& block)
{
    if (block.vtx.empty() || !block.vtx[0] || !block.vtx[0]->IsCoinBase()) return false;
    for (const auto& tx:block.vtx) if (!tx) return false;
    const int index=GetWitnessCommitmentIndex(block);
    if (index==NO_WITNESS_COMMITMENT)
        return std::none_of(block.vtx.begin(),block.vtx.end(),[](const auto& tx){return tx->HasWitness();});
    const auto& stack=block.vtx[0]->vin[0].scriptWitness.stack;
    if (stack.size()!=1 || stack[0].size()!=32 || block.vtx[0]->vout[index].nValue!=0) return false;
    auto root=BlockWitnessMerkleRoot(block);
    CHash256().Write(root).Write(stack[0]).Finalize(root);
    return std::equal(root.begin(),root.end(),block.vtx[0]->vout[index].scriptPubKey.begin()+6);
}
bool PrepareFoundingWitness(CBlock& block)
{
    if (block.vtx.empty() || !block.vtx[0] || !block.vtx[0]->IsCoinBase()) return false;
    for (const auto& tx:block.vtx) if (!tx) return false;
    if (GetWitnessCommitmentIndex(block)!=NO_WITNESS_COMMITMENT) return false;
    if (block.vtx[0]->HasWitness()) return false;
    if (std::none_of(block.vtx.begin()+1,block.vtx.end(),[](const auto& tx){return tx->HasWitness();}))
        return true;
    CMutableTransaction cb(*block.vtx[0]);
    std::vector<unsigned char> nonce(32,0);
    auto root=BlockWitnessMerkleRoot(block);
    CHash256().Write(root).Write(nonce).Finalize(root);
    CScript script;
    script.resize(MINIMUM_WITNESS_COMMITMENT);
    script[0]=OP_RETURN;script[1]=0x24;script[2]=0xaa;script[3]=0x21;script[4]=0xa9;script[5]=0xed;
    std::copy(root.begin(),root.end(),script.begin()+6);
    cb.vout.emplace_back(0,script);
    cb.vin[0].scriptWitness.stack={nonce};
    block.vtx[0]=MakeTransactionRef(std::move(cb));
    block.m_checked_merkle_root=false;
    block.m_checked_witness_commitment=false;
    block.fChecked=false;
    return CheckFoundingWitness(block);
}
std::optional<RecordedCoins> RecordedBlockCoins(const WorkRewardPolicy& policy,
    const IssuanceRecord& parent,const IssuanceRecord& current,const CBlock& block,const CBlockUndo& undo)
{
    using namespace xnuva::amount;
    if (!policy.Valid() || !current.StorageFollows(parent) ||
        current.block!=block.GetHash() || block.hashPrevBlock!=parent.block ||
        block.vtx.empty() || undo.vtxundo.size()!=block.vtx.size()-1) return {};
    for (const auto& tx:block.vtx) if (!tx) return {};
    const bool stake=DeclaresStake(block.nVersion);
    if (stake && (!current.hybrid.Is(HybridProof::Stake) || block.vtx.size()<2)) return {};
    if (!stake && current.hybrid.Tracked() && !current.hybrid.Is(HybridProof::Work)) return {};
    if (current.issued.migration!=parent.issued.migration ||
        current.issued.restitution!=parent.issued.restitution) return {};
    RecordedCoins result{0,std::vector<std::vector<CAmount>>(block.vtx.size())};
    const size_t reward_index=stake?1:0;
    CAmount fees=0,eligible_fees=0;
    for (size_t i=0;i<block.vtx.size();++i) {
        if (i==reward_index) continue;
        if (i==0) {
            result.eligibility[i].resize(block.vtx[i]->vout.size(),0);
            continue;
        }
        const auto transfer=TransferEligibility(*block.vtx[i],undo.vtxundo[i-1].vprevout);
        if (!transfer) return {};
        const auto f=CheckedAdd(fees,transfer->fees,MAX_LIFETIME_ATOMS);
        const auto e=CheckedAdd(eligible_fees,transfer->eligible_fees,MAX_LIFETIME_ATOMS);
        if (!f || !e) return {};
        fees=*f;eligible_fees=*e;
        result.eligibility[i]=transfer->outputs;
    }
    if (!stake) {
        const auto work=AccountWorkBlock(policy,parent,block,current.height,undo);
        if (!work || work->record.issued!=current.issued || work->fees!=fees) return {};
        result.eligibility[0]=work->eligible;
    } else {
        const auto& tx=*block.vtx[1];
        if (tx.vin.size()!=1 || tx.vout.size()<3 || tx.vout.size()>4 ||
            undo.vtxundo[0].vprevout.size()!=1 || tx.vout[0].nValue!=0) return {};
        const auto& coin=undo.vtxundo[0].vprevout[0];
        if (!coin.ValidStakeEligibility() || coin.IsSpent() || coin.out!=tx.vout[1]) return {};
        const CAmount dev=tx.vout.size()==4?tx.vout[3].nValue:0;
        if (tx.vout.size()==4 && tx.vout[3].scriptPubKey!=policy.development_script) return {};
        const auto claim=AccountOrdinary(policy.limits,parent.issued,current.height,
            {ProofKind::Stake,fees,tx.vout[2].nValue,dev});
        if (!claim || claim->next!=current.issued) return {};
        auto& out=result.eligibility[1];
        out.resize(tx.vout.size(),0);
        out[1]=coin.stake_eligible;
        out[2]=claim->public_subsidy+std::min(claim->public_fees,
            eligible_fees-std::min(eligible_fees,claim->development_fees));
    }
    const auto pub=CheckedAdd(current.issued.mining-parent.issued.mining,
        current.issued.staking-parent.issued.staking,MAX_LIFETIME_ATOMS);
    if (!pub) return {};
    const auto gross=CheckedAdd(*pub,current.issued.development-parent.issued.development,MAX_LIFETIME_ATOMS);
    if (!gross) return {};
    result.subsidy=*gross;
    return result;
}
} // namespace xnuva::founding
