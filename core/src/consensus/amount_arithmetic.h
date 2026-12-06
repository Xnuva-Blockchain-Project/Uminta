// Copyright (c) 2009-2010 Satoshi Nakamoto
// Copyright (c) 2009-present The Bitcoin Core developers
// Copyright (c) 2026 The XNUVA Blockchain Project
// Distributed under the MIT software license, see COPYING.
#ifndef XNUVA_CONSENSUS_AMOUNT_ARITHMETIC_H
#define XNUVA_CONSENSUS_AMOUNT_ARITHMETIC_H

#include <cstdint>
#include <optional>

namespace xnuva::amount {

// Signed atomic amounts; the consumer supplies its own transaction limit.
// This is not an issuance schedule, lifetime supply check or currency policy.
using AtomicAmount = std::int64_t;

constexpr bool InRange(AtomicAmount value, AtomicAmount limit) noexcept
{
    return value >= 0 && value <= limit;
}

// Nonnegative amounts only. Validate operands before arithmetic, including
// when the caller supplies the maximum representable signed integer.
constexpr std::optional<AtomicAmount> CheckedAdd(
    AtomicAmount left, AtomicAmount right, AtomicAmount limit) noexcept
{
    if (!InRange(left, limit) || !InRange(right, limit) ||
        right > limit - left) return std::nullopt;
    return left + right;
}

constexpr std::optional<AtomicAmount> CheckedSubtract(
    AtomicAmount left, AtomicAmount right, AtomicAmount limit) noexcept
{
    if (!InRange(left, limit) || !InRange(right, limit) ||
        right > left) return std::nullopt;
    return left - right;
}

} // namespace xnuva::amount
#endif
