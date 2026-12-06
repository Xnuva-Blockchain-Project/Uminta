// Copyright (c) 2026 The XNUVA Blockchain Project
// Distributed under the MIT software license, see COPYING.
#ifndef XNUVA_CONSENSUS_TX_VALUE_H
#define XNUVA_CONSENSUS_TX_VALUE_H
#include <consensus/amount_arithmetic.h>

namespace xnuva::tx {

// Accumulates only validated, nonnegative atomic amounts. Failure leaves
// the previous total unchanged. Callers authenticate the actual prevouts.
class ValueAccumulator {
    amount::AtomicAmount m_total{0};
    amount::AtomicAmount m_limit;
public:
    explicit constexpr ValueAccumulator(amount::AtomicAmount limit) noexcept
        : m_limit(limit) {}
    [[nodiscard]] constexpr bool Add(amount::AtomicAmount value) noexcept
    {
        const auto next = amount::CheckedAdd(m_total, value, m_limit);
        if (!next) return false;
        m_total = *next;
        return true;
    }
    [[nodiscard]] constexpr amount::AtomicAmount Total() const noexcept
    {
        return m_total;
    }
};

// Ordinary transaction conservation only, not a subsidy or coinstake rule.
// No authorization or lifetime issuance claim follows from this result.
[[nodiscard]] constexpr std::optional<amount::AtomicAmount> OrdinaryFee(
    amount::AtomicAmount inputs, amount::AtomicAmount outputs,
    amount::AtomicAmount limit) noexcept
{
    return amount::CheckedSubtract(inputs, outputs, limit);
}

} // namespace xnuva::tx
#endif
