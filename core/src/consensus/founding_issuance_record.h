// SPDX-License-Identifier: MIT
// Branch-bound issuance records stored with native chainstate, not a side DB.
#pragma once
#include <consensus/founding_issuance.h>
#include <consensus/founding_hybrid_history.h>
#include <serialize.h>
#include <uint256.h>

namespace xnuva::founding {
struct IssuanceRecord {
    uint256 block, parent;
    int32_t height{0};
    Issued issued;
    HybridHistory hybrid{};
    bool operator==(const IssuanceRecord&) const = default;
    SERIALIZE_METHODS(IssuanceRecord, obj) {
        READWRITE(obj.block, obj.parent, obj.height, obj.issued.mining,
            obj.issued.staking, obj.issued.development, obj.issued.migration,
            obj.issued.restitution, obj.hybrid);
    }
    bool WellFormed() const {
        using xnuva::amount::CheckedAdd;
        if (block.IsNull() || height < 0 || !hybrid.WellFormed(height, block)) return false;
        if (height == 0) return parent.IsNull() && issued == Issued{};
        if (parent.IsNull() || parent == block) return false;
        Atoms total{0};
        for (const auto value : {issued.mining, issued.staking, issued.development,
                                 issued.migration, issued.restitution}) {
            const auto sum = CheckedAdd(total, value, MAX_LIFETIME_ATOMS);
            if (!sum) return false;
            total = *sum;
        }
        return true;
    }
    bool Follows(const IssuanceRecord& prev) const {
        return WellFormed() && prev.WellFormed() && height > 0 &&
            parent == prev.block && int64_t{height} == int64_t{prev.height} + 1 &&
            issued.mining >= prev.issued.mining && issued.staking >= prev.issued.staking &&
            issued.development >= prev.issued.development &&
            issued.migration >= prev.issued.migration && issued.restitution >= prev.issued.restitution;
    }
    // Storage continuity includes proof-history continuity. Accounting adapters
    // first derive monetary totals and then attach authenticated proof history.
    bool StorageFollows(const IssuanceRecord& prev) const {
        if (!Follows(prev) || !hybrid.Follows(prev.hybrid, height, block)) return false;
        if (!hybrid.Tracked()) return true;
        // Ordinary proof records never authorize reserve issuance or the other
        // proof's subsidy category.
        return issued.migration == prev.issued.migration &&
            issued.restitution == prev.issued.restitution &&
            (hybrid.Is(HybridProof::Work) ? issued.staking == prev.issued.staking :
             hybrid.Is(HybridProof::Stake) && issued.mining == prev.issued.mining);
    }
};
} // namespace xnuva::founding
