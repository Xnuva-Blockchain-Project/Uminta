// Copyright (c) 2009-2010 Satoshi Nakamoto
// Copyright (c) 2009-present The Bitcoin Core developers
// Copyright (c) 2026 The XNUVA Blockchain Project
// Distributed under the MIT software license, see COPYING.
#ifndef XNUVA_AMOUNT_DECIMAL_H
#define XNUVA_AMOUNT_DECIMAL_H
#include <consensus/amount_arithmetic.h>
#include <charconv>
#include <cstddef>
#include <stdexcept>
#include <string>
#include <string_view>

namespace xnuva::amount {

constexpr AtomicAmount DecimalScale(unsigned digits) noexcept
{
    if (digits > 18) return 0;
    AtomicAmount scale = 1;
    while (digits--) scale *= 10;
    return scale;
}

// No locale, floating point, currency label or lifetime supply policy.
inline std::string FormatDecimal(AtomicAmount value, unsigned digits,
                                 unsigned minimum_fraction)
{
    const auto scale = DecimalScale(digits);
    if (!scale || minimum_fraction > digits)
        throw std::invalid_argument("invalid decimal precision");
    // Unsigned magnitude avoids negating the minimum signed amount.
    const auto magnitude = value < 0
        ? std::uint64_t{0} - static_cast<std::uint64_t>(value)
        : static_cast<std::uint64_t>(value);
    char buffer[32];
    auto whole = std::to_chars(buffer, buffer + sizeof(buffer),
                               magnitude / static_cast<std::uint64_t>(scale));
    std::string result(buffer, whole.ptr);
    if (digits) {
        auto fraction = std::to_chars(buffer, buffer + sizeof(buffer),
                                       magnitude % static_cast<std::uint64_t>(scale));
        std::string part(buffer, fraction.ptr);
        part.insert(0, digits - part.size(), '0');
        while (part.size() > minimum_fraction && part.back() == '0')
            part.pop_back();
        if (!part.empty()) { result.push_back('.'); result += part; }
    }
    if (value < 0) result.insert(0, 1, '-');
    return result;
}

// Parses an already-trimmed nonnegative amount. Legacy callers can retain
// the whole-digit guard and acceptance of a bare decimal point.
inline std::optional<AtomicAmount> ParseDecimal(
    std::string_view text, unsigned digits, AtomicAmount limit,
    std::size_t maximum_whole_digits, bool allow_bare_point) noexcept
{
    const auto scale = DecimalScale(digits);
    if (!scale || limit < 0 || text.empty()) return std::nullopt;
    AtomicAmount whole = 0, fraction = 0;
    std::size_t whole_digits = 0;
    unsigned fraction_digits = 0;
    bool point = false, saw_digit = false;
    const auto whole_limit = limit / scale;
    for (const char c : text) {
        if (c == '.' && !point) { point = true; continue; }
        if (c < '0' || c > '9') return std::nullopt;
        saw_digit = true;
        const AtomicAmount d = c - '0';
        if (!point) {
            if (++whole_digits > maximum_whole_digits ||
                d > whole_limit || whole > (whole_limit - d) / 10)
                return std::nullopt;
            whole = whole * 10 + d;
        } else {
            if (fraction_digits == digits) return std::nullopt;
            ++fraction_digits;
            fraction = fraction * 10 + d;
        }
    }
    if (!saw_digit && !(point && allow_bare_point)) return std::nullopt;
    while (fraction_digits < digits) { fraction *= 10; ++fraction_digits; }
    return CheckedAdd(whole * scale, fraction, limit);
}

} // namespace xnuva::amount
#endif
