// SPDX-License-Identifier: MIT
// Pinned offline development vector; NOT a production network identity.
#pragma once
#include <cstdint>
#include <string_view>
namespace xnuva::founding::regtest {
inline constexpr std::uint32_t TIME = 1796515200;
inline constexpr std::uint32_t BITS = 0x207fffff;
inline constexpr std::uint32_t NONCE = 0;
inline constexpr std::string_view SEED_DOMAIN = "Uminta/Profundus/regtest/genesis/RandomX-v2";
inline constexpr char SEED[] = "2f9475f4543ada6e5bb92a9d9d914de0f57d58a387907bec6c5c0b3e753cca3a";
inline constexpr char MERKLE[] = "c9f72ebd8c0c10b4daa4500031861ba71082f6216f2fc4c747e5b398aee7ecf7";
inline constexpr char BLOCK_ID[] = "f6a04b942988f723eb75d4d39e32220b33401ffcf48594773460dc19f6aa7d2f";
inline constexpr char PROOF[] = "28589babb068a99a8bd03d22aaecc5295e6d876ae937178d93a3cd402284ef8e";
}
