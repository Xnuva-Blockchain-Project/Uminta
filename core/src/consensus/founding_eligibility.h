// SPDX-License-Identifier: MIT
// Adapted from Numoneta's native eligibility_policy.h and staged Allocate
// at 6caab3a343cf64538646d3ab09860398da7e80c2. No new eligible value.
#pragma once
#include <coins.h>
#include <consensus/amount_arithmetic.h>
#include <algorithm>
#include <span>
#include <vector>

namespace xnuva::founding {
struct TransferProvenance {
    std::vector<CAmount> outputs;
    CAmount fees, eligible_fees;
};
inline std::optional<TransferProvenance> TransferEligibility(
    const CTransaction& tx, std::span<const Coin> spent)
{
    using namespace xnuva::amount;
    if (tx.IsCoinBase() || spent.size() != tx.vin.size()) return {};
    CAmount value{0}, eligible{0};
    for (const auto& coin : spent) {
        if (coin.IsSpent() || !coin.ValidStakeEligibility()) return {};
        const auto v = CheckedAdd(value, coin.out.nValue, MAX_MONEY);
        const auto e = CheckedAdd(eligible, coin.stake_eligible, MAX_MONEY);
        if (!v || !e || *e > *v) return {};
        value = *v;
        eligible = *e;
    }
    TransferProvenance result{};
    result.outputs.reserve(tx.vout.size());
    // Eligible-first in serialized output order. Burns extinguish eligibility;
    // remaining eligible fees are reported for separate reward accounting.
    for (const auto& out : tx.vout) {
        if (!MoneyRange(out.nValue) || out.nValue > value) return {};
        const auto e = std::min(eligible, out.nValue);
        result.outputs.push_back(out.scriptPubKey.IsUnspendable() ? 0 : e);
        eligible -= e;
        value -= out.nValue;
    }
    result.fees = value;
    result.eligible_fees = eligible;
    return result;
}
}
