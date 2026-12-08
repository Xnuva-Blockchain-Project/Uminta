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
// Offline engineering candidates; not assigned to a network factory.
inline constexpr uint32_t GENESIS_TIME=1796745600;
inline constexpr uint32_t GENESIS_BITS=0x1f03a411; // zero-value offline proof
inline constexpr uint32_t WORK_LIMIT_BITS=0x1f03a411; // 100 H/s reference floor
inline constexpr uint32_t INITIAL_WORK_BITS=0x1e7f328b; // measured four-worker host
inline constexpr uint32_t STAKE_LIMIT_BITS=0x1d0174b7; // 1 UMTA / 16s / 472s reference
inline constexpr uint32_t INITIAL_STAKE_BITS=STAKE_LIMIT_BITS; // issuance-clamped
// Operator-generated public vector, held pending independent fresh-process
// re-verification and final production approval.
inline constexpr uint32_t GENESIS_NONCE=83;
inline constexpr char GENESIS_MERKLE[]="c9f72ebd8c0c10b4daa4500031861ba71082f6216f2fc4c747e5b398aee7ecf7";
inline constexpr char GENESIS_BLOCK_ID[]="2747cbcdc7fe738c13bb2aa2c317a2bc947710dc338a12fbdb5608b6ed5ee6e4";
inline constexpr char GENESIS_PROOF[]="00035245c2d66d55ddceb3f141c337ece4e0370d4de4c0efa2e7b6f893700d9d";
// Explicit candidate verification units: one dual authorization costs
// one unit; a protected coinstake plus header consumes two. Conservative
// founding budget pending affected-path performance and security review.
inline constexpr uint64_t SHIELD_AUTHORIZATION_COST=1;
inline constexpr uint64_t SHIELD_BLOCK_LIMIT=16;
inline constexpr uint32_t STAKE_TIMESTAMP_MASK=15;
inline constexpr uint32_t RETARGET_INTERVALS=16;
// Local branch service resource bounds; NOT a consensus reorg limit or a
// hard filesystem quota. Public service remains held.
inline constexpr int BRANCH_STEPS=8;
inline constexpr uint64_t BRANCH_CACHE_BYTES=32ULL*1024*1024;
inline constexpr uint64_t BRANCH_SCRATCH_BYTES=1024ULL*1024*1024;
// Immutable public destination is populated only from owner-verified custody.
// Owner-verified native witness-v0 development funding script; private custody remains offline on the workstation.
inline constexpr std::array<unsigned char,22> DEVELOPMENT_SCRIPT{
    0x00,0x14,0x64,0xb5,0x04,0x42,0x81,0xc9,0xd8,0x60,0x54,
    0xcb,0x75,0x36,0x71,0x9a,0xfd,0x13,0x8a,0x11,0x21,0xce};
// Owner-authorised mainnet startup and P2P activation for pre-release operation.
// This is not a public package release or a claim of completed operational QA.
inline constexpr bool RELEASE_ENABLED=true;
} // namespace xnuva::founding::mainnet_candidate
