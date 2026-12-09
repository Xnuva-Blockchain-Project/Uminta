// SPDX-License-Identifier: MIT
// Branch-local hybrid candidate; no live proof admission or fork choice.
#pragma once
#include <consensus/founding_stake.h>
#include <consensus/params.h>

namespace xnuva::founding {
struct HybridPolicy {
    WorkRewardPolicy reward;
    uint256 work_limit, stake_limit;
    uint32_t stake_timestamp_mask{15};
    // Candidate smoothing window, not an approved production constant.
    uint32_t retarget_intervals{16};
    bool fixed_work_target{false}; // explicit isolated native regtest profile only
    bool issuance_bounded_stake{false}; // adaptive production only; never alter fixture targets
    uint32_t initial_work_bits{0}, initial_stake_bits{0}; // zero only for existing fixtures
    bool Valid() const;
};
struct HybridCandidate {
    HybridProof proof;
    IssuanceRecord record;
    size_t reward_tx_index;
    std::vector<CAmount> eligibility;
};
// Construct the exact explicit operational-regtest policy from immutable params.
std::optional<HybridPolicy> OperationalRegtestPolicy(const Consensus::Params& params);
// Resolve work/reward targets from immutable founding params. The adaptive
// profile is preparation only: production network construction remains held.
std::optional<HybridPolicy> FoundingHybridPolicy(const Consensus::Params& params);
// Header-only work target projection; no issuance or stake validity is conferred.
// Requires a parent indexed through the native header admission/reopen path.
std::optional<uint32_t> NextHeaderWorkBits(const HybridPolicy& policy, const CBlockIndex& parent);
// Called only after independent genesis authentication; genesis earns no credit.
HybridHistory GenesisProofHistory(const uint256& genesis);
std::optional<uint32_t> NextHybridBits(const HybridPolicy& policy,
    const IssuanceRecord& parent, HybridProof proof);
// Internal transition for a previously authenticated full proof. Never call
// with a received header alone. Fixture callers must label synthetic history.
std::optional<HybridHistory> DeriveVerifiedHistory(const HybridPolicy& policy,
    const IssuanceRecord& parent, const CBlockHeader& header,
    const std::optional<COutPoint>& stake_kernel);
// Shared deterministic candidate ordering. Greater computational work
// first; compare anchor hashes before comparing height, so a longer
// stake suffix cannot win across different equal-work anchors. Within an
// anchor, height represents the length of the stake suffix. Stable tip hash
// breaks equal-height ties. This is ordering, not proof authentication,
// finality, or resistance to grinding. All inputs must come from the same
// genesis and independently verified history before selecting a live tip.
inline int CompareFoundingOrder(const arith_uint256& aw,const uint256& aa,int ah,const uint256& at,
    const arith_uint256& bw,const uint256& ba,int bh,const uint256& bt)
{
    if (aw!=bw) return aw>bw?1:-1;
    if (aa!=ba) return ba<aa?1:-1; // native uint256 lexicographic order
    if (ah!=bh) return ah>bh?1:-1;
    if (at!=bt) return bt<at?1:-1;
    return 0;
}
// Only authenticated records may be supplied by the caller.
std::optional<int> CompareHybridCandidates(const IssuanceRecord& a,
    const IssuanceRecord& b);
// Host must have already validated ordinary transaction/script rules and
// constructed native undo; this validates actual proof, accounting and
// authenticated parent history. Detached signature is candidate-only.
std::optional<HybridCandidate> CheckHybridCandidate(const HybridPolicy& policy,
    const Consensus::Params& params, const CBlockIndex& parent,
    const CCoinsViewCache& parent_view, const CBlock& block,
    const CBlockUndo& undo, std::span<const unsigned char> stake_signature,
    HybridProofFailure* failure=nullptr)
    EXCLUSIVE_LOCKS_REQUIRED(cs_main);
} // namespace xnuva::founding
