// SPDX-License-Identifier: MIT
// Adapted from Asveru issuance.hpp (ffe6c1d9c6968cf5319c157cfae1ee9950ab9524).
// Pure parent-state transition; host must authenticate proof, fees, principal,
// recipient and parent state. No real claim authorisation or persistence here.
#pragma once
#include <consensus/founding_emission.h>
#include <consensus/amount_arithmetic.h>
#include <algorithm>

namespace xnuva::founding {
enum class ProofKind { Work, Stake };
struct IssuanceLimits {
    Atoms ordinary, migration, restitution;
};
struct Issued {
    Atoms mining{0}, staking{0}, development{0}, migration{0}, restitution{0};
    bool operator==(const Issued&) const = default;
};
inline constexpr bool ValidLimits(const IssuanceLimits& l) noexcept
{
    using xnuva::amount::InRange;
    return InRange(l.ordinary, MAX_LIFETIME_ATOMS) &&
        InRange(l.migration, MAX_LIFETIME_ATOMS - l.ordinary) &&
        l.restitution == MAX_LIFETIME_ATOMS - l.ordinary - l.migration;
}
// Owner-approved production envelope, 8 December 2026. Historical
// Numoneta restitution remains with Numoneta; no Uminta restitution issuance.
// The old qualification fixture retains its original independent limits.
inline constexpr IssuanceLimits PRODUCTION_ISSUANCE_LIMITS{
    50'000'000 * ATOMS_PER_UNIT, 50'000'000 * ATOMS_PER_UNIT, 0};
static_assert(ValidLimits(PRODUCTION_ISSUANCE_LIMITS));
inline constexpr bool MatchesProductionLimits(const IssuanceLimits& l) noexcept
{
    return l.ordinary==PRODUCTION_ISSUANCE_LIMITS.ordinary &&
        l.migration==PRODUCTION_ISSUANCE_LIMITS.migration &&
        l.restitution==PRODUCTION_ISSUANCE_LIMITS.restitution;
}
inline constexpr bool ValidIssued(const Issued& s, const IssuanceLimits& l, Atoms height) noexcept
{
    using xnuva::amount::InRange;
    if (!ValidLimits(l)) return false;
    const auto scheduled = GrossScheduled(l.ordinary, height);
    if (!scheduled) return false;
    const auto cap = PublicBudgets(*scheduled);
    return cap && InRange(s.mining, cap->mining) &&
        InRange(s.staking, cap->staking) && InRange(s.development, cap->development) &&
        InRange(s.migration, l.migration) && InRange(s.restitution, l.restitution) &&
        (height != 0 || (s.migration == 0 && s.restitution == 0));
}
struct OrdinaryClaim {
    ProofKind proof;
    Atoms fees;                // independently validated ordinary fees
    Atoms public_reward;       // claimed outputs excluding preserved stake principal
    Atoms development_output;  // verified recipient amount, including fee contribution
};
struct OrdinaryResult {
    Issued next;
    Atoms public_subsidy, development_subsidy, public_fees, development_fees;
    Atoms unclaimed_gross;
};
// A block cannot claim previous heights' unused gross allowance. A selected
// proof can use this height's gross allowance within its cumulative category
// ceiling. No automatic reallocation between categories. Actual claims may
// be below the scheduled ceiling. Reserve counters are carried unchanged.
inline constexpr std::optional<OrdinaryResult> AccountOrdinary(
    const IssuanceLimits& l, const Issued& prev, Atoms height, const OrdinaryClaim& c) noexcept
{
    using namespace xnuva::amount;
    if (height <= 0 || !ValidIssued(prev, l, height - 1) ||
        !CheckedAdd(c.public_reward, c.development_output, MAX_LIFETIME_ATOMS)) return {};
    const auto df = DevelopmentFee(c.fees);
    const auto budget = GrossBlockBudget(l.ordinary, height);
    if (!df || !budget || c.development_output < *df) return {};
    // Reserve development fees first, then attribute actual public claims to
    // remaining fees before any new subsidy. The developer receives exactly
    // floor(actual ordinary issuance / 100), not 1% of an unclaimed allowance.
    const Atoms pf = std::min(c.public_reward, c.fees - *df);
    const Atoms ps = c.public_reward - pf;
    const Atoms ds = c.development_output - *df;
    const auto gross = CheckedAdd(ps, ds, *budget);
    if (!gross || ds != *gross / DEVELOPMENT_SUBSIDY_DENOMINATOR) return {};
    Issued next = prev;
    switch (c.proof) {
    case ProofKind::Work: {
        const auto amount = CheckedAdd(prev.mining, ps, l.ordinary);
        if (!amount) return {};
        next.mining = *amount;
        break;
    }
    case ProofKind::Stake: {
        const auto amount = CheckedAdd(prev.staking, ps, l.ordinary);
        if (!amount) return {};
        next.staking = *amount;
        break;
    }
    default: return {};
    }
    const auto dev = CheckedAdd(prev.development, ds, l.ordinary);
    if (!dev) return {};
    next.development = *dev;
    if (!ValidIssued(next, l, height)) return {};
    return OrdinaryResult{next, ps, ds, pf, *df, *budget - *gross};
}
} // namespace xnuva::founding
