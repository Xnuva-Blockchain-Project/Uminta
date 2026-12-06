// SPDX-License-Identifier: MIT
// Founding policy constants; not yet wired into native consensus.
#ifndef XNUVA_CONSENSUS_FOUNDING_MONETARY_POLICY_H
#define XNUVA_CONSENSUS_FOUNDING_MONETARY_POLICY_H
#include <array>
#include <cstdint>
#include <limits>
namespace xnuva::founding {
inline constexpr std::int64_t ATOMS_PER_UNIT = 100'000'000;
inline constexpr std::int64_t MAX_LIFETIME_UNITS = 100'000'000;
static_assert(MAX_LIFETIME_UNITS <= std::numeric_limits<std::int64_t>::max() / ATOMS_PER_UNIT);
inline constexpr std::int64_t MAX_LIFETIME_ATOMS = MAX_LIFETIME_UNITS * ATOMS_PER_UNIT;
static_assert(MAX_LIFETIME_ATOMS == 10'000'000'000'000'000LL);
// Inactive reserve allowances are not UTXOs and must not originate stake weight.
// Actual enforcement and per-category limits belong to the native issuance ledger.
inline constexpr std::int64_t DEVELOPMENT_SUBSIDY_NUMERATOR = 1;
inline constexpr std::int64_t DEVELOPMENT_SUBSIDY_DENOMINATOR = 100;
static_assert(DEVELOPMENT_SUBSIDY_NUMERATOR < DEVELOPMENT_SUBSIDY_DENOMINATOR);
// Fee contribution redistributes existing value; it is not newly minted subsidy.
inline constexpr std::int64_t DEVELOPMENT_FEE_NUMERATOR = 1;
inline constexpr std::int64_t DEVELOPMENT_FEE_DENOMINATOR = 200;
static_assert(DEVELOPMENT_FEE_NUMERATOR < DEVELOPMENT_FEE_DENOMINATOR);
// Golden Ratio-inspired split of public subsidy after development deduction.
inline constexpr std::int64_t MINING_PUBLIC_SHARE_NUMERATOR = 618;
inline constexpr std::int64_t STAKING_PUBLIC_SHARE_NUMERATOR = 382;
inline constexpr std::int64_t PUBLIC_SHARE_DENOMINATOR = 1000;
static_assert(MINING_PUBLIC_SHARE_NUMERATOR + STAKING_PUBLIC_SHARE_NUMERATOR == PUBLIC_SHARE_DENOMINATOR);
// Approved emission envelope, not a per-block subsidy implementation.
inline constexpr std::int64_t TARGET_BLOCK_SECONDS = 180;
// Adaptive proof production targets, not mandatory block slots or fork-choice weights.
inline constexpr std::int64_t POW_TARGET_NUMERATOR = 618;
inline constexpr std::int64_t POS_TARGET_NUMERATOR = 382;
inline constexpr std::int64_t PROOF_TARGET_DENOMINATOR = 1000;
static_assert(POW_TARGET_NUMERATOR + POS_TARGET_NUMERATOR == PROOF_TARGET_DENOMINATOR);
inline constexpr std::int64_t MINING_MATURITY_BLOCKS = 256;
inline constexpr std::int64_t STAKE_MATURITY_BLOCKS = 512;
inline constexpr std::int64_t MINIMUM_STAKE_ATOMS = ATOMS_PER_UNIT;
inline constexpr std::int64_t RANDOMX_SEED_EPOCH_BLOCKS = 2048;
static_assert(STAKE_MATURITY_BLOCKS >= MINING_MATURITY_BLOCKS);
inline constexpr std::int64_t EMISSION_EPOCH_BLOCKS = 7'475'200;
inline constexpr std::array<std::int64_t, 6> EMISSION_EPOCH_WEIGHTS{1618, 1000, 618, 382, 236, 146};
inline constexpr std::int64_t EMISSION_WEIGHT_DENOMINATOR = 4000;
inline constexpr std::int64_t EMISSION_TOTAL_BLOCKS = EMISSION_EPOCH_BLOCKS * EMISSION_EPOCH_WEIGHTS.size();
static_assert(EMISSION_TOTAL_BLOCKS == 44'851'200);
static_assert([] { std::int64_t sum = 0; for (auto w : EMISSION_EPOCH_WEIGHTS) sum += w; return sum; }() == EMISSION_WEIGHT_DENOMINATOR);
inline constexpr bool UNCLAIMED_RESERVES_SPENDABLE = false;
inline constexpr bool UNCLAIMED_RESERVES_STAKABLE = false;
inline constexpr bool UNCLAIMED_RESERVES_REDISTRIBUTABLE = false;
}
#endif
