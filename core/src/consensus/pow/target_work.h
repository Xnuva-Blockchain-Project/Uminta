// Copyright (c) 2009-2010 Satoshi Nakamoto
// Copyright (c) 2009-present The Bitcoin Core developers
// Copyright (c) 2026 The XNUVA Blockchain Project
// Distributed under the MIT software license, see COPYING.
#ifndef XNUVA_CONSENSUS_POW_TARGET_WORK_H
#define XNUVA_CONSENSUS_POW_TARGET_WORK_H

#include <cstdint>
#include <optional>

namespace xnuva::consensus_pow {

// The target type must implement the consumer's original compact decoding,
// fixed-width arithmetic and comparisons. No chain parameters are selected.
template <typename Target>
std::optional<Target> DecodePositiveTarget(std::uint32_t bits)
{
    Target target;
    bool negative;
    bool overflow;
    target.SetCompact(bits, &negative, &overflow);
    if (negative || overflow || target == 0) return std::nullopt;
    return target;
}

template <typename Target>
std::optional<Target> DecodeLimitedTarget(std::uint32_t bits, const Target& limit)
{
    auto target = DecodePositiveTarget<Target>(bits);
    if (!target || *target > limit) return std::nullopt;
    return target;
}

// Preserve historical work accounting: do not apply a network limit here.
// This is an arithmetic contribution, not proof of block/header validity.
// The caller requires a type with the original 256-bit complement semantics.
template <typename Target>
Target WorkForCompact(std::uint32_t bits)
{
    const auto target = DecodePositiveTarget<Target>(bits);
    if (!target) return 0;
    return (~*target / (*target + 1)) + 1;
}

} // namespace xnuva::consensus_pow
#endif
