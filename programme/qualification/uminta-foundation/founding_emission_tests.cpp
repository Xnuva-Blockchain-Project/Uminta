// SPDX-License-Identifier: MIT
#include <consensus/founding_emission.h>
#include <cstdlib>
#include <iostream>
using namespace xnuva::founding;
static void Require(bool ok) { if (!ok) std::abort(); }
int main()
{
    constexpr Atoms budget = 40'000'000 * ATOMS_PER_UNIT;
    constexpr std::array<Atoms, 6> expected{16'180'000, 10'000'000, 6'180'000, 3'820'000, 2'360'000, 1'460'000};
    Require(!GrossScheduled(-1, 0) && !GrossScheduled(budget, -1));
    Require(!GrossScheduled(MAX_LIFETIME_ATOMS + 1, 1));
    Require(GrossBlockBudget(budget, 0) == 0 && GrossBlockBudget(budget, EMISSION_TOTAL_BLOCKS + 1) == 0);
    Require(GrossScheduled(budget, 0) == 0 && GrossScheduled(budget, EMISSION_TOTAL_BLOCKS) == budget);
    Atoms prefix = 0;
    for (Atoms i = 0; i < 6; ++i) {
        prefix += expected[i] * ATOMS_PER_UNIT;
        Require(GrossScheduled(budget, (i + 1) * EMISSION_EPOCH_BLOCKS) == prefix);
    }
    Atoms prev = 0;
    for (Atoms h = 1; h <= EMISSION_TOTAL_BLOCKS; ++h) {
        const auto now = *GrossScheduled(budget, h);
        Require(now >= prev && now <= budget);
        Require(*GrossBlockBudget(budget, h) == now - prev);
        prev = now;
    }
    Require(prev == budget);
    Atoms previous_step = MAX_LIFETIME_ATOMS;
    for (Atoms h = BLOCKS_PER_STEP; h <= EMISSION_TOTAL_BLOCKS; h += BLOCKS_PER_STEP) {
        const Atoms step = *GrossScheduled(budget, h) - *GrossScheduled(budget, h - BLOCKS_PER_STEP);
        Require(step <= previous_step && step > 0);
        previous_step = step;
    }
    const auto split = *PublicBudgets(budget);
    Require(split.mining == 24'472'800 * ATOMS_PER_UNIT);
    Require(split.staking == 15'127'200 * ATOMS_PER_UNIT);
    Require(split.development == 400'000 * ATOMS_PER_UNIT);
    Require(!PublicBudgets(-1) && !DevelopmentFee(-1));
    Require(DevelopmentFee(199) == 0 && DevelopmentFee(200) == 1);
    Require(DevelopmentFee(MAX_LIFETIME_ATOMS) == MAX_LIFETIME_ATOMS / 200);
    Require(GrossScheduled(MAX_LIFETIME_ATOMS, EMISSION_TOTAL_BLOCKS) == MAX_LIFETIME_ATOMS);
    Require(GrossScheduled(0, 1) == 0);
    std::cout << "PASS: all 44,851,200 scheduled heights, six budgets, 1,536 descending steps, category caps and fee bounds\n";
}
