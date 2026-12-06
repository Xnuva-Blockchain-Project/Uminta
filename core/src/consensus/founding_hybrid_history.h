// SPDX-License-Identifier: MIT
// Durable branch-local proof history. No credit for unvalidated headers.
#pragma once
#include <consensus/founding_proof_type.h>
#include <arith_uint256.h>
#include <consensus/pow/target_work.h>
#include <serialize.h>
#include <uint256.h>
#include <limits>

namespace xnuva::founding {
struct ProofLane {
    uint64_t count{0};
    uint256 last_block;
    uint32_t last_time{0}, prior_time{0}, last_bits{0};
    bool operator==(const ProofLane&) const = default;
    SERIALIZE_METHODS(ProofLane, obj) {
        READWRITE(obj.count, obj.last_block, obj.last_time, obj.prior_time, obj.last_bits);
    }
    bool WellFormed() const {
        if (count == 0) return *this == ProofLane{};
        return !last_block.IsNull() && last_time != 0 && last_bits != 0 &&
            (count == 1 ? prior_time == 0 : prior_time != 0);
    }
    bool Follows(const ProofLane& prev, const uint256& block) const {
        return WellFormed() && prev.WellFormed() &&
            prev.count < std::numeric_limits<uint64_t>::max() &&
            count == prev.count + 1 && last_block == block &&
            prior_time == prev.last_time;
    }
};
struct HybridHistory {
    // Explicitly serialized byte; only 0..3 are valid.
    uint8_t proof{static_cast<uint8_t>(HybridProof::Untracked)};
    uint256 modifier;
    ProofLane work, stake;
    // Only independently authenticated computational work contributes.
    // No fabricated chainwork from a PoS header's unweighted target.
    uint256 proven_work;
    bool operator==(const HybridHistory&) const = default;
    SERIALIZE_METHODS(HybridHistory, obj) {
        READWRITE(obj.proof, obj.modifier, obj.work, obj.stake, obj.proven_work);
    }
    bool Tracked() const { return proof != static_cast<uint8_t>(HybridProof::Untracked); }
    bool Is(HybridProof kind) const { return proof == static_cast<uint8_t>(kind); }
    bool WellFormed(int32_t height, const uint256& block) const {
        if (!Tracked()) return *this == HybridHistory{};
        if (height < 0 || block.IsNull() || !work.WellFormed() || !stake.WellFormed()) return false;
        if (height == 0)
            return Is(HybridProof::Genesis) && work.count == 0 &&
                stake.count == 0 && proven_work.IsNull();
        const auto h = static_cast<uint64_t>(height);
        if (work.count > h || stake.count != h - work.count ||
            work.count == 0 || proven_work.IsNull()) return false;
        if (Is(HybridProof::Work)) return work.last_block == block;
        if (Is(HybridProof::Stake)) return stake.count != 0 && stake.last_block == block;
        return false;
    }
    bool Follows(const HybridHistory& prev, int32_t height, const uint256& block) const {
        if (!WellFormed(height, block) || Tracked() != prev.Tracked()) return false;
        if (!Tracked()) return true;
        if (height <= 0) return false;
        if (Is(HybridProof::Work)) {
            const auto credit = xnuva::consensus_pow::WorkForCompact<arith_uint256>(work.last_bits);
            const auto old_work = UintToArith256(prev.proven_work);
            const auto sum = old_work + credit;
            return credit != 0 && sum > old_work && proven_work == ArithToUint256(sum) &&
                work.Follows(prev.work, block) && stake == prev.stake;
        }
        if (Is(HybridProof::Stake))
            return stake.Follows(prev.stake, block) && work == prev.work &&
                proven_work == prev.proven_work;
        return false;
    }
};
} // namespace xnuva::founding
