// SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
#include <cstddef>

namespace xnuva::founding {
// Isolated candidate bit, distinct from existing Taproot/testdummy bits.
// Header identity commits the type; it does NOT authenticate a stake.
inline constexpr uint32_t STAKE_VERSION_BIT = uint32_t{1} << 26;
inline constexpr bool DeclaresStake(int32_t version)
{
    return (static_cast<uint32_t>(version) & STAKE_VERSION_BIT) != 0;
}
// Exact shared laboratory witness size (Schnorr + ML-DSA-65).
// Classical stake signatures retain their independent 72-byte validation limit.
inline constexpr std::size_t PROTECTED_STAKE_WITNESS_BYTES=5366;
enum class HybridProof : uint8_t { Untracked = 0, Genesis = 1, Work = 2, Stake = 3 };
} // namespace xnuva::founding
