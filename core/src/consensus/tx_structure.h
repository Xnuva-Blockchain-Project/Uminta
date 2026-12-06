// Copyright (c) 2017-present The Bitcoin Core developers
// Copyright (c) 2026 The XNUVA Blockchain Project
// Distributed under the MIT software license, see COPYING.
#ifndef XNUVA_CONSENSUS_TX_STRUCTURE_H
#define XNUVA_CONSENSUS_TX_STRUCTURE_H

#include <consensus/amount_arithmetic.h>
#include <set>
#include <type_traits>
#include <utility>

namespace xnuva::tx {

// Caller supplies the actual output amounts and currency-specific limit.
// Preserve the first failing output and the original negative/individual/
// aggregate distinction. Empty outputs are checked by the native caller.
enum class OutputResult { valid, negative, individual_limit, total_limit };

template <typename Outputs, typename AmountOf>
OutputResult CheckOutputAmounts(const Outputs& outputs, AmountOf amount_of,
                               amount::AtomicAmount limit)
{
    amount::AtomicAmount total = 0;
    for (const auto& output : outputs) {
        const amount::AtomicAmount value = amount_of(output);
        if (value < 0) return OutputResult::negative;
        if (value > limit) return OutputResult::individual_limit;
        const auto next = amount::CheckedAdd(total, value, limit);
        if (!next) return OutputResult::total_limit;
        total = *next;
    }
    return OutputResult::valid;
}

// Consumer-defined outpoint identity and ordering. This checks uniqueness
// only, not existence, ownership, maturity or spend authorization.
template <typename Inputs, typename OutpointOf>
bool UniqueInputs(const Inputs& inputs, OutpointOf outpoint_of)
{
    using Key = std::remove_cvref_t<decltype(outpoint_of(*inputs.begin()))>;
    std::set<Key> seen;
    for (const auto& input : inputs) {
        if (!seen.insert(outpoint_of(input)).second) return false;
    }
    return true;
}

} // namespace xnuva::tx
#endif
