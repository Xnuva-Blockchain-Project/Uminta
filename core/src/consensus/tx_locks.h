// Copyright (c) 2017-present The Bitcoin Core developers
// Copyright (c) 2026 The XNUVA Blockchain Project
// Distributed under the MIT software license, see COPYING.
#ifndef XNUVA_CONSENSUS_TX_LOCKS_H
#define XNUVA_CONSENSUS_TX_LOCKS_H
#include <algorithm>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace xnuva::tx {

template <typename Inputs, typename SequenceOf>
bool IsFinal(std::uint32_t lock_time, int height, std::int64_t time,
             std::int64_t threshold, std::uint32_t final_sequence,
             const Inputs& inputs, SequenceOf sequence_of)
{
    if (lock_time == 0) return true;
    if (static_cast<std::int64_t>(lock_time) <
        (static_cast<std::int64_t>(lock_time) < threshold
            ? static_cast<std::int64_t>(height) : time)) return true;
    for (const auto& input : inputs)
        if (sequence_of(input) != final_sequence) return false;
    return true;
}

struct SequenceRules {
    std::uint32_t disable_flag;
    std::uint32_t time_flag;
    std::uint32_t mask;
    unsigned granularity;
};

// The consumer supplies activation state, valid prevout heights and the
// authenticated ancestor median time. Arithmetic preconditions are inherited:
// height/time sums must fit their signed types and masked shifts fit uint32_t.
// The returned pair records the last invalid height/time, not the first valid.
template <typename Inputs, typename SequenceOf, typename MedianTimeOf>
std::pair<int, std::int64_t> CalculateRelativeLocks(
    bool enforce, const Inputs& inputs, std::vector<int>& prev_heights,
    SequenceRules rules, SequenceOf sequence_of, MedianTimeOf median_time_of)
{
    assert(prev_heights.size() == inputs.size());
    int min_height = -1;
    std::int64_t min_time = -1;
    if (!enforce) return {min_height, min_time};
    for (std::size_t i = 0; i < inputs.size(); ++i) {
        const std::uint32_t sequence = sequence_of(inputs[i]);
        if (sequence & rules.disable_flag) {
            prev_heights[i] = 0;
            continue;
        }
        const int coin_height = prev_heights[i];
        if (sequence & rules.time_flag) {
            const std::int64_t coin_time = median_time_of(std::max(coin_height - 1, 0));
            min_time = std::max(min_time, coin_time +
                static_cast<std::int64_t>((sequence & rules.mask) << rules.granularity) - 1);
        } else {
            min_height = std::max(min_height,
                coin_height + static_cast<int>(sequence & rules.mask) - 1);
        }
    }
    return {min_height, min_time};
}

constexpr bool RelativeLocksSatisfied(int height, std::int64_t parent_median_time,
    std::pair<int, std::int64_t> locks) noexcept
{
    return locks.first < height && locks.second < parent_median_time;
}

} // namespace xnuva::tx
#endif
