// Copyright (c) 2026 The XNUVA Blockchain Project
// Distributed under the MIT software license.

#ifndef AURZOLA_MONETARY_POLICY_H
#define AURZOLA_MONETARY_POLICY_H

#include <cstdint>

namespace aurzola::monetary {

inline constexpr std::int64_t ATOMIC_UNITS = 100000000;

inline constexpr std::int64_t MAX_LIFETIME_ISSUANCE =
    4200000LL * ATOMIC_UNITS;

inline constexpr std::int64_t INITIAL_SUBSIDY =
    10LL * ATOMIC_UNITS;

inline constexpr int HALVING_INTERVAL = 210000;

inline constexpr int COINBASE_MATURITY = 20;

inline constexpr int RECOVERY_HEIGHT = 18000;

inline constexpr std::int64_t RECOVERY_OUTPUT_COUNT = 4931;

inline constexpr std::int64_t RECOVERY_OUTPUT_VALUE =
    10LL * ATOMIC_UNITS;

inline constexpr std::int64_t RECOVERY_TOTAL =
    RECOVERY_OUTPUT_COUNT * RECOVERY_OUTPUT_VALUE;

inline constexpr int RECOVERY_REPAYMENT_BLOCKS =
    HALVING_INTERVAL - RECOVERY_HEIGHT;

inline constexpr int FIRST_ZERO_SUBSIDY_HEIGHT =
    6300000;

constexpr std::int64_t ScheduledLifetimeSubsidy()
{
    std::int64_t total = 0;

    for (auto reward = INITIAL_SUBSIDY;
         reward > 0;
         reward >>= 1) {
        total += reward * HALVING_INTERVAL;
    }

    return total;
}

static_assert(RECOVERY_TOTAL ==
              49310LL * ATOMIC_UNITS);

static_assert(RECOVERY_REPAYMENT_BLOCKS == 192000);

static_assert(ScheduledLifetimeSubsidy() ==
              419999997270000LL);

static_assert(ScheduledLifetimeSubsidy() <=
              MAX_LIFETIME_ISSUANCE);


constexpr std::int64_t BaseSubsidy(
    int height, int interval)
{
    if (height < 0 || interval <= 0)
        return 0;

    const int halvings = height / interval;

    if (halvings >= 64)
        return 0;

    return INITIAL_SUBSIDY >> halvings;
}

constexpr std::int64_t RecoveryDeduction(
    int height, int activation, int interval)
{
    if (activation < 0 ||
        activation >= interval ||
        height < activation ||
        height >= interval)
        return 0;

    const std::int64_t blocks = interval - activation;
    const auto base = RECOVERY_TOTAL / blocks;
    const auto remainder = RECOVERY_TOTAL % blocks;

    return base + (height - activation < remainder ? 1 : 0);
}

constexpr std::int64_t BlockSubsidy(
    int height, int interval, int activation)
{
    const auto subsidy = BaseSubsidy(height, interval);
    const auto deduction =
        RecoveryDeduction(height, activation, interval);

    return deduction > subsidy ? 0 : subsidy - deduction;
}

constexpr std::int64_t RecoveryAdvance(
    int height, int activation)
{
    return activation >= 0 && height == activation
        ? RECOVERY_TOTAL : 0;
}

static_assert(BaseSubsidy(0, HALVING_INTERVAL)
              == INITIAL_SUBSIDY);

static_assert(BaseSubsidy(210000, HALVING_INTERVAL)
              == 5 * ATOMIC_UNITS);

static_assert(BaseSubsidy(6300000, HALVING_INTERVAL)
              == 0);

} // namespace aurzola::monetary


#endif // AURZOLA_MONETARY_POLICY_H
