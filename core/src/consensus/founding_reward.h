// SPDX-License-Identifier: MIT
// Native work reward adapter. No coinstake or migration claim admission.
#pragma once
#include <consensus/founding_issuance_record.h>
#include <consensus/founding_eligibility.h>
#include <primitives/block.h>
#include <undo.h>

namespace xnuva::founding {
struct WorkRewardPolicy {
    IssuanceLimits limits;
    CScript development_script;
    bool Valid() const {
        return ValidLimits(limits) && !development_script.empty() &&
            development_script.size() <= MAX_SCRIPT_SIZE && !development_script.IsUnspendable();
    }
};
struct WorkRewardResult {
    IssuanceRecord record;
    Atoms fees;
    std::vector<CAmount> eligible;
};
// Native caller authenticates header, proof type, transactions and undo.
// This function independently accounts for actual outputs, not a miner's
// requested subsidy or an unauthenticated fee total.
inline std::optional<WorkRewardResult> AccountWorkBlock(
    const WorkRewardPolicy& policy, const IssuanceRecord& parent,
    const CBlock& block, int height, const CBlockUndo& undo)
{
    using namespace xnuva::amount;
    if (DeclaresStake(block.nVersion) || !policy.Valid() || !parent.WellFormed() ||
        int64_t{height} != int64_t{parent.height} + 1 ||
        block.hashPrevBlock != parent.block || block.vtx.empty() ||
        !block.vtx[0]->IsCoinBase() || undo.vtxundo.size() != block.vtx.size() - 1) return {};
    // Reserve counters cannot be advanced by an ordinary reward.
    Atoms fees{0}, eligible_fees{0};
    for (size_t i = 1; i < block.vtx.size(); ++i) {
        const auto transfer = TransferEligibility(*block.vtx[i], undo.vtxundo[i-1].vprevout);
        if (!transfer) return {};
        const auto total = CheckedAdd(fees, transfer->fees, MAX_LIFETIME_ATOMS);
        const auto eligible = CheckedAdd(eligible_fees, transfer->eligible_fees, MAX_LIFETIME_ATOMS);
        if (!total || !eligible || *eligible > *total) return {};
        fees = *total;
        eligible_fees = *eligible;
    }
    const auto& cb = *block.vtx[0];
    if (cb.vout.empty()) return {};
    Atoms pub{0}, dev{0};
    std::optional<size_t> dev_index;
    for (size_t i = 0; i < cb.vout.size(); ++i) {
        const auto& out = cb.vout[i];
        if (!MoneyRange(out.nValue)) return {};
        if (i == 1 && out.scriptPubKey == policy.development_script) {
            dev_index = i;
            dev = out.nValue;
        } else {
            // The development output, when present, has one canonical index.
            if (out.scriptPubKey == policy.development_script) return {};
            const auto total = CheckedAdd(pub, out.nValue, MAX_LIFETIME_ATOMS);
            if (!total) return {};
            pub = *total;
        }
    }
    const auto claim = AccountOrdinary(policy.limits, parent.issued, height,
        {ProofKind::Work, fees, pub, dev});
    if (!claim) return {};
    if ((dev > 0) != dev_index.has_value()) return {};
    // The required development fee consumes eligible fees first. Any remaining
    // eligible fee value can transfer to public outputs; no fee mints eligibility.
    // Unclaimed fees and burns extinguish the corresponding eligibility.
    Atoms available_eligible_fees = eligible_fees - std::min(eligible_fees, claim->development_fees);
    Atoms public_fees = claim->public_fees;
    std::vector<CAmount> result(cb.vout.size(), 0);
    for (size_t i = 0; i < cb.vout.size(); ++i) {
        if (dev_index && i == *dev_index) continue;
        const auto& out = cb.vout[i];
        const Atoms fee_part = std::min(public_fees, out.nValue);
        const Atoms eligible_part = std::min(available_eligible_fees, fee_part);
        public_fees -= fee_part;
        available_eligible_fees -= eligible_part;
        if (!out.scriptPubKey.IsUnspendable())
            result[i] = eligible_part + (out.nValue - fee_part);
    }
    IssuanceRecord record{block.GetHash(), parent.block, height, claim->next};
    if (!record.Follows(parent)) return {};
    return WorkRewardResult{record, fees, std::move(result)};
}
} // namespace xnuva::founding
