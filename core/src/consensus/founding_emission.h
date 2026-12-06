// SPDX-License-Identifier: MIT
// Deterministic ordinary issuance envelope; not a proof-specific reward authorisation.
#pragma once
#include <consensus/founding_monetary_policy.h>
#include <optional>

namespace xnuva::founding {
using Atoms = std::int64_t;
inline constexpr Atoms EMISSION_STEPS = 256;
inline constexpr Atoms BLOCKS_PER_STEP = EMISSION_EPOCH_BLOCKS / EMISSION_STEPS;
static_assert(BLOCKS_PER_STEP * EMISSION_STEPS == EMISSION_EPOCH_BLOCKS);

// Callers guarantee 0 <= n <= d <= 1,000,000 and 0 <= v <= lifetime cap.
// Quotient/remainder decomposition avoids overflowing v*n.
constexpr Atoms Fraction(Atoms v, Atoms n, Atoms d) noexcept
{
    return (v / d) * n + ((v % d) * n) / d;
}

// Prefix of 256 descending rate steps. Last epoch tapers further near exhaustion.
constexpr Atoms StepPrefix(Atoms j, bool last) noexcept
{
    if (!last) return j * (1536 - j);
    if (j <= 192) return j * (2561 - j) / 2;
    const Atoms k = j - 192;
    return 192 * (2561 - 192) / 2 + 17 * k * (129 - k) / 2;
}
static_assert(StepPrefix(256, false) == 327680);
static_assert(StepPrefix(256, true) == 262784);

// Scheduled gross entitlement at the end of height h, irrespective of claims.
// Zero at genesis; saturates at budget. Never replenished by burns or underclaims.
constexpr std::optional<Atoms> GrossScheduled(Atoms budget, Atoms h) noexcept
{
    if (budget < 0 || budget > MAX_LIFETIME_ATOMS || h < 0) return std::nullopt;
    if (h >= EMISSION_TOTAL_BLOCKS) return budget;
    const Atoms epoch = h / EMISSION_EPOCH_BLOCKS;
    const Atoms offset = h % EMISSION_EPOCH_BLOCKS;
    Atoms prefix = 0;
    for (Atoms i = 0; i < epoch; ++i) prefix += EMISSION_EPOCH_WEIGHTS[i];
    const Atoms before = Fraction(budget, prefix, EMISSION_WEIGHT_DENOMINATOR);
    const Atoms end = Fraction(budget, prefix + EMISSION_EPOCH_WEIGHTS[epoch], EMISSION_WEIGHT_DENOMINATOR);
    const bool last = epoch == static_cast<Atoms>(EMISSION_EPOCH_WEIGHTS.size()) - 1;
    const Atoms step = offset / BLOCKS_PER_STEP;
    const Atoms within = offset % BLOCKS_PER_STEP;
    const Atoms total = StepPrefix(EMISSION_STEPS, last);
    const Atoms step_begin = Fraction(end - before, StepPrefix(step, last), total);
    const Atoms step_end = Fraction(end - before, StepPrefix(step + 1, last), total);
    return before + step_begin + Fraction(step_end - step_begin, within, BLOCKS_PER_STEP);
}

constexpr std::optional<Atoms> GrossBlockBudget(Atoms budget, Atoms height) noexcept
{
    if (height < 0 || budget < 0 || budget > MAX_LIFETIME_ATOMS) return std::nullopt;
    if (height == 0 || height > EMISSION_TOTAL_BLOCKS) return 0;
    return *GrossScheduled(budget, height) - *GrossScheduled(budget, height - 1);
}

struct CategoryBudget { Atoms mining; Atoms staking; Atoms development; };
// Cumulative ceiling only: a proof-type ledger must decide actual claims.
constexpr std::optional<CategoryBudget> PublicBudgets(Atoms gross) noexcept
{
    if (gross < 0 || gross > MAX_LIFETIME_ATOMS) return std::nullopt;
    const Atoms dev = gross / DEVELOPMENT_SUBSIDY_DENOMINATOR;
    const Atoms pub = gross - dev;
    const Atoms mining = Fraction(pub, MINING_PUBLIC_SHARE_NUMERATOR, PUBLIC_SHARE_DENOMINATOR);
    return CategoryBudget{mining, pub - mining, dev};
}
constexpr std::optional<Atoms> DevelopmentFee(Atoms fees) noexcept
{
    if (fees < 0 || fees > MAX_LIFETIME_ATOMS) return std::nullopt;
    return fees / DEVELOPMENT_FEE_DENOMINATOR;
}
} // namespace xnuva::founding
