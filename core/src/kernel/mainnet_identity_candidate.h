// SPDX-License-Identifier: MIT
// Proposed independent mainnet identity; no network construction or launch.
// Verify address/port/magic uniqueness before assigning these in Main().
#pragma once
#include <array>
#include <cstdint>
#include <string_view>

namespace xnuva::founding::mainnet_candidate {
// SHA256 of the exact ASCII seed domain, displayed in uint256 byte order.
// Same convention as the independently pinned regtest genesis seed.
inline constexpr std::string_view SEED_DOMAIN="Uminta/Profundus/mainnet/genesis/RandomX-v2";
inline constexpr char SEED[]="1cf7203d9f110a4dd2bd362793bda8daa5611408be60fbba43a2bb1b450b2188";
// First four SHA256 bytes of the exact ASCII network-magic domain.
inline constexpr std::string_view MAGIC_DOMAIN="Uminta/Profundus/mainnet/network-magic/v1";
inline constexpr std::array<unsigned char,4> MAGIC{0xca,0x01,0x11,0xb8};
inline constexpr uint16_t RPC_PORT=28341; // already assigned by base params
inline constexpr uint16_t P2P_PORT=28342; // candidate, not bound
inline constexpr std::string_view BECH32_HRP="umta"; // candidate
// No production timestamp, nonce, target, recipient or activation here.
} // namespace xnuva::founding::mainnet_candidate
