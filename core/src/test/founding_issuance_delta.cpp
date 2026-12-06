// SPDX-License-Identifier: MIT
#include <consensus/founding_issuance.h>
#include <consensus/founding_eligibility.h>
#include <streams.h>
#include <undo.h>
#include <iostream>
#include <stdexcept>

using namespace xnuva::founding;
static void Require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}
int main() {
    try {
        constexpr IssuanceLimits limits{40'000'000 * ATOMS_PER_UNIT,
            50'000'000 * ATOMS_PER_UNIT, 10'000'000 * ATOMS_PER_UNIT};
        Require(ValidLimits(limits), "provisional envelope");
        Require(!ValidLimits({limits.ordinary, limits.migration, limits.restitution + 1}), "lifetime overflow");
        Require(!AccountOrdinary(limits, {}, 0, {ProofKind::Work, 0, 0, 0}), "zero genesis");
        const auto work = AccountOrdinary(limits, {}, 1, {ProofKind::Work, 200, 298, 2});
        Require(work && work->public_subsidy == 99 && work->development_subsidy == 1 &&
            work->public_fees == 199 && work->development_fees == 1, "fees first and actual subsidy");
        Require(!AccountOrdinary(limits, {}, 1, {ProofKind::Work, 200, 299, 1}), "developer subsidy underpayment");
        Require(!AccountOrdinary(limits, {}, 1, {ProofKind::Work, 200, 298, 0}), "developer fee underpayment");
        Require(!AccountOrdinary(limits, {}, 1, {ProofKind::Work, 200, 298, 3}), "developer overpayment");
        const auto stake = AccountOrdinary(limits, work->next, 2, {ProofKind::Stake, 0, 99, 1});
        Require(stake && stake->next.mining == 99 && stake->next.staking == 99 &&
            stake->next.development == 2, "proof category accounting");
        const auto replacement = AccountOrdinary(limits, work->next, 2, {ProofKind::Work, 0, 99, 1});
        Require(replacement && replacement->next.mining == 198 && replacement->next.staking == 0, "branch parent transition");
        const auto cap = PublicBudgets(*GrossScheduled(limits.ordinary, 1));
        Require(cap.has_value(), "category ceiling");
        Require(!AccountOrdinary(limits, {}, 1, {ProofKind::Work, 0, cap->mining + 1, (cap->mining + 1) / 99}), "category overshoot");
        Require(!AccountOrdinary(limits, {}, 2, {ProofKind::Work, 0, *GrossBlockBudget(limits.ordinary, 2) + 1, 0}), "block gross overshoot");
        Require(!AccountOrdinary(limits, {0, 0, 0, 1, 0}, 1, {ProofKind::Work, 0, 0, 0}), "no issued reserves at genesis");
        const auto tail = AccountOrdinary(limits, stake->next, EMISSION_TOTAL_BLOCKS + 1, {ProofKind::Work, 400, 398, 2});
        Require(tail && tail->next == stake->next, "fee-only post emission");
        Require(!AccountOrdinary(limits, stake->next, EMISSION_TOTAL_BLOCKS + 1, {ProofKind::Work, 400, 399, 2}), "no tail subsidy");

        const CScript script = CScript() << OP_TRUE;
        Coin coin{CTxOut{100, script}, 512, false};
        coin.stake_eligible = 70;
        DataStream disk;
        disk << coin;
        Coin restored;
        disk >> restored;
        Require(restored.stake_eligible == 70 && restored.out == coin.out && disk.empty(), "native Coin roundtrip");
        CTxUndo undo;
        undo.vprevout.push_back(coin);
        DataStream undo_bytes;
        undo_bytes << undo;
        CTxUndo decoded;
        undo_bytes >> decoded;
        Require(decoded.vprevout.size() == 1 && decoded.vprevout[0].stake_eligible == 70 && undo_bytes.empty(), "native undo roundtrip");
        Coin ineligible{CTxOut{10, script}, 513, false};
        Coin malformed = coin;
        malformed.stake_eligible = 101;
        Require(!malformed.ValidStakeEligibility(), "reject excess eligibility");
        restored.Clear();
        Require(restored.stake_eligible == 0 && restored.IsSpent(), "clear spent eligibility");
        CMutableTransaction tx;
        tx.vin.resize(2);
        tx.vin[0].prevout = COutPoint{Txid::FromUint256(uint256{1}), 0};
        tx.vin[1].prevout = COutPoint{Txid::FromUint256(uint256{2}), 0};
        tx.vout.emplace_back(20, CScript() << OP_RETURN);
        tx.vout.emplace_back(30, script);
        const std::vector<Coin> inputs{coin, ineligible};
        const auto prov = TransferEligibility(CTransaction{tx}, inputs);
        Require(prov && prov->outputs == std::vector<CAmount>{0,30} &&
            prov->fees == 60 && prov->eligible_fees == 20, "burn, output and eligible fee conservation");
        std::cout << "PASS: proof-specific issuance ceilings, fees-first claims, parent transitions, native Coin/undo provenance and transfer conservation\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "FAIL: " << e.what() << '\n';
        return 1;
    }
}
