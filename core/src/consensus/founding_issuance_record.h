// SPDX-License-Identifier: MIT
// Branch-bound issuance records stored with native chainstate, not a side DB.
#pragma once
#include <consensus/founding_issuance.h>
#include <serialize.h>
#include <uint256.h>

namespace xnuva::founding {
struct IssuanceRecord {
    uint256 block, parent;
    int32_t height{0};
    Issued issued;
    bool operator==(const IssuanceRecord&) const = default;
    SERIALIZE_METHODS(IssuanceRecord, obj) {
        READWRITE(obj.block, obj.parent, obj.height, obj.issued.mining,
            obj.issued.staking, obj.issued.development, obj.issued.migration,
            obj.issued.restitution);
    }
    bool WellFormed() const {
        using xnuva::amount::CheckedAdd;
        if (block.IsNull() || height < 0) return false;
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
};
} // namespace xnuva::founding
