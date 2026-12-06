// Copyright (c) The Bitcoin Core developers
// Copyright (c) 2026 The XNUVA Blockchain Project
// Distributed under the MIT software license, see COPYING.
#ifndef XNUVA_FEE_RATIO_ARITHMETIC_H
#define XNUVA_FEE_RATIO_ARITHMETIC_H
#include <cstdint>
#include <utility>

namespace xnuva::fee {
// Internal arithmetic contract: positive divisor and representable rounded
// result are required. No fee policy, currency or transaction format.
/** Helper function for 32*64 signed multiplication, returning an unspecified but totally
 *  ordered type. This is a fallback version, separate so it can be tested on platforms where
 *  it isn't actually needed. */
inline std::pair<int64_t, uint32_t> MulFallback(int64_t a, int32_t b) noexcept
{
    int64_t low = int64_t{static_cast<uint32_t>(a)} * b;
    int64_t high = (a >> 32) * b;
    return {high + (low >> 32), static_cast<uint32_t>(low)};
}

/** Helper function for 96/32 signed division, rounding towards negative infinity (if
 *  round_down) or positive infinity (if !round_down). This is a fallback version, separate so
 *  that it can be tested on platforms where it isn't actually needed.
 *
 * The exact behavior with negative n does not really matter, but this implementation chooses
 * to be consistent for testability reasons.
 *
 * The result must fit in an int64_t, and d must be strictly positive. */
inline int64_t DivFallback(std::pair<int64_t, uint32_t> n, int32_t d, bool round_down) noexcept
{
    // Compute quot_high = n.first / d, so the result becomes
    // (n.second + (n.first - quot_high * d) * 2**32) / d + (quot_high * 2**32), or
    // (n.second + (n.first % d) * 2**32) / d + (quot_high * 2**32).
    int64_t quot_high = n.first / d;
    // Evaluate the parenthesized expression above, so the result becomes
    // n_low / d + (quot_high * 2**32)
    int64_t n_low = ((n.first % d) << 32) + n.second;
    // Evaluate the division so the result becomes quot_low + quot_high * 2**32. It is possible
    // that the / operator here rounds in the wrong direction (if n_low is not a multiple of
    // size, and is (if round_down) negative, or (if !round_down) positive). If so, make a
    // correction.
    int64_t quot_low = n_low / d;
    int32_t mod_low = n_low % d;
    quot_low += (mod_low > 0) - (mod_low && round_down);
    // Combine and return the result
    return (quot_high << 32) + quot_low;
}

#ifdef __SIZEOF_INT128__
/** Helper function for 32*64 signed multiplication, returning an unspecified but totally
 *  ordered type. This is a version relying on __int128. */
inline __int128 Mul(int64_t a, int32_t b) noexcept
{
    return __int128{a} * b;
}

/** Helper function for 96/32 signed division, rounding towards negative infinity (if
 *  round_down), or towards positive infinity (if !round_down). This is a
 *  version relying on __int128.
 *
 * The result must fit in an int64_t, and d must be strictly positive. */
inline int64_t Div(__int128 n, int32_t d, bool round_down) noexcept
{
    // Compute the division.
    int64_t quot = n / d;
    int32_t mod = n % d;
    // Correct result if the / operator above rounded in the wrong direction.
    return quot + ((mod > 0) - (mod && round_down));
}
#else
inline constexpr auto Mul = MulFallback;
inline constexpr auto Div = DivFallback;
#endif

} // namespace xnuva::fee
#endif
