// SPDX-License-Identifier: MIT
// Shared producer reward planning for native PoW and PoS candidate templates.
#pragma once
#include <consensus/founding_hybrid.h>

namespace xnuva::founding {
struct RewardPlan {
    CAmount gross, public_amount, development_amount;
    OrdinaryResult accounted;
};
// Choose the greatest permissible current-height gross subsidy, not an
// entitlement to prior unused blocks. Reuse AccountOrdinary as final oracle.
std::optional<RewardPlan> PlanReward(const IssuanceLimits& limits,
    const Issued& parent, int height, ProofKind proof, CAmount fees);
std::optional<CMutableTransaction> BuildWorkReward(const WorkRewardPolicy& policy,
    const IssuanceRecord& parent, int height, CAmount fees, const CScript& producer);
std::optional<CMutableTransaction> BuildStakeReward(const WorkRewardPolicy& policy,
    const IssuanceRecord& parent, const CBlockHeader& header, int height,
    CAmount fees, const COutPoint& kernel, const Coin& principal, const CScript& producer);
// Prepare a canonical witness commitment when needed; call before finalizing
// merkle root, mining or signing the complete header.
bool PrepareFoundingWitness(CBlock& block);
bool CheckFoundingWitness(const CBlock& block);
struct RecordedCoins {
    CAmount subsidy;
    std::vector<std::vector<CAmount>> eligibility;
};
// For a previously authenticated block and checksum-verified undo only.
// Reconstruct output provenance for the native UTXO statistics index.
std::optional<RecordedCoins> RecordedBlockCoins(const WorkRewardPolicy& policy,
    const IssuanceRecord& parent,const IssuanceRecord& current,const CBlock& block,const CBlockUndo& undo);
} // namespace xnuva::founding
