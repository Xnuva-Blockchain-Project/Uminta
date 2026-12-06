// SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>

namespace xnuva::founding {
// Isolated candidate bit, distinct from existing Taproot/testdummy bits.
// Header identity commits the type; it does NOT authenticate a stake.
inline constexpr uint32_t STAKE_VERSION_BIT = uint32_t{1} << 26;
inline constexpr bool DeclaresStake(int32_t version)
{
    return (static_cast<uint32_t>(version) & STAKE_VERSION_BIT) != 0;
}
enum class HybridProof : uint8_t { Untracked = 0, Genesis = 1, Work = 2, Stake = 3 };
} // namespace xnuva::founding
