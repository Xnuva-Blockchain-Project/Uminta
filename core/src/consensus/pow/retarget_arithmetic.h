// Copyright (c) 2009-2010 Satoshi Nakamoto
// Copyright (c) 2009-present The Bitcoin Core developers
// Copyright (c) 2023-present The TAO Core developers
// Copyright (c) 2026 The XNUVA Blockchain Project
// Distributed under the MIT software license, see COPYING.
#ifndef XNUVA_CONSENSUS_POW_RETARGET_ARITHMETIC_H
#define XNUVA_CONSENSUS_POW_RETARGET_ARITHMETIC_H

#include <cstdint>

namespace xnuva::consensus_pow {

// Historical shift/multiply/divide/shift/clamp sequence. The caller chooses
// the elapsed and target periods, the limit and the fixed-width target type.
// This is NOT a universal retarget policy. Instantiate only for target
// types with the same arithmetic semantics; periods must be valid for them.
// Do not change operation order, widen arithmetic, or substitute a rounding
// rule without independent consensus review.
template <typename Target>
Target ScaleLegacyTarget(Target target, const Target& limit,
                         std::int64_t elapsed, std::int64_t target_period)
{
    const bool shift = target.bits() > limit.bits() - 1;
    if (shift) target >>= 1;
    target *= elapsed;
    target /= target_period;
    if (shift) target <<= 1;
    if (target > limit) target = limit;
    return target;
}

} // namespace xnuva::consensus_pow
#endif
