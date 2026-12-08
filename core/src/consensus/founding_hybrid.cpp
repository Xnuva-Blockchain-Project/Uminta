// SPDX-License-Identifier: MIT
// Same-proof retarget structure adapted from pinned Asveru native adapter
// and XNUVA PoS engine. Founding time/limits are independent of donor chains.
#include <consensus/founding_hybrid.h>
#include <kernel/regtest_genesis_vector.h>
#include <consensus/pow/pow_contextual_hash.h>
#include <consensus/merkle.h>
#include <pow.h>
#include <boost/multiprecision/cpp_int.hpp>
#include <algorithm>
#include <limits>

namespace xnuva::founding {
namespace {
using Wide = boost::multiprecision::cpp_int;
Wide WideTarget(const uint256& v)
{
    Wide result{0};
    for (int i = 31; i >= 0; --i) {
        result <<= 8;
        result += v.data()[i];
    }
    return result;
}
uint32_t Compact(Wide value)
{
    uint256 bytes;
    for (unsigned i = 0; i < 32; ++i) {
        bytes.data()[i] = static_cast<unsigned char>(static_cast<unsigned>(value & 255));
        value >>= 8;
    }
    return UintToArith256(bytes).GetCompact();
}
bool ParentMatches(const IssuanceRecord& record, const CBlockIndex& parent)
{
    if (!parent.phashBlock || record.block != parent.GetBlockHash() ||
        record.height != parent.nHeight || !record.WellFormed() ||
        !record.hybrid.Tracked()) return false;
    if (record.height == 0) return record.hybrid.Is(HybridProof::Genesis) &&
        !parent.pprev;
    if (!parent.pprev || record.parent != parent.pprev->GetBlockHash()) return false;
    const bool stake = record.hybrid.Is(HybridProof::Stake);
    if (stake != DeclaresStake(parent.nVersion)) return false;
    const auto& lane = stake ? record.hybrid.stake : record.hybrid.work;
    return lane.last_block == record.block && lane.last_time == parent.nTime &&
        lane.last_bits == parent.nBits;
}
int64_t Spacing(bool seen_stake, HybridProof kind)
{
    if (kind == HybridProof::Work && !seen_stake)
        return TARGET_BLOCK_SECONDS; // bootstrap without mandatory PoS slots
    const auto share = kind == HybridProof::Work ? POW_TARGET_NUMERATOR : POS_TARGET_NUMERATOR;
    // Integer ceiling of the inter-arrival target of each proof type.
    return (TARGET_BLOCK_SECONDS * PROOF_TARGET_DENOMINATOR + share - 1) / share;
}
} // namespace

bool HybridPolicy::Valid() const
{
    const auto valid_initial=[](uint32_t bits,const uint256& limit) {
        const auto target=DeriveTarget(bits,limit);
        return target && target->GetCompact()==bits;
    };
    if (issuance_bounded_stake &&
        (!initial_work_bits || !initial_stake_bits || fixed_work_target)) return false;
    if ((initial_work_bits && !valid_initial(initial_work_bits,work_limit)) ||
        (initial_stake_bits && !valid_initial(initial_stake_bits,stake_limit))) return false;
    return reward.Valid() && !work_limit.IsNull() && !stake_limit.IsNull() &&
        retarget_intervals >= 2 && retarget_intervals <= 1024 &&
        stake_timestamp_mask <= 255 &&
        (stake_timestamp_mask & (stake_timestamp_mask + 1)) == 0;
}

std::optional<HybridPolicy> OperationalRegtestPolicy(const Consensus::Params& params)
{
    if (params.founding_adaptive || params.founding_shield || params.founding_genesis ||
        !params.founding_issuance_limits || !params.fPowNoRetargeting ||
        params.hashGenesisBlock!=uint256{regtest::BLOCK_ID}) return {};
    arith_uint256 stake;
    stake.SetCompact(0x1d00ffff);
    HybridPolicy policy{{*params.founding_issuance_limits,
        CScript(params.founding_development_script.begin(),params.founding_development_script.end())},
        params.powLimit,ArithToUint256(stake),15,16,true};
    if (!policy.Valid()) return {};
    return policy;
}

HybridHistory GenesisProofHistory(const uint256& genesis)
{
    HybridHistory result;
    result.proof = static_cast<uint8_t>(HybridProof::Genesis);
    result.modifier = NextStakeModifier(genesis, uint256{});
    return result;
}

namespace {
std::optional<uint32_t> NextLaneBits(const HybridPolicy& policy,
    const ProofLane& lane, const uint256& limit, HybridProof proof, bool seen_stake)
{
    const auto configured=proof==HybridProof::Work?policy.initial_work_bits:policy.initial_stake_bits;
    const uint32_t initial=configured?configured:UintToArith256(limit).GetCompact();
    const auto initial_target=DeriveTarget(initial,limit);
    if (!initial_target || initial_target->GetCompact()!=initial) return {};
    if (lane.count == 0 || (proof==HybridProof::Work && policy.fixed_work_target)) return initial;
    const auto prior = DeriveTarget(lane.last_bits, limit);
    if (!prior || prior->GetCompact() != lane.last_bits) return {};
    if (lane.count == 1) return lane.last_bits;
    const int64_t spacing = Spacing(seen_stake, proof);
    const int64_t elapsed = std::clamp(int64_t{lane.last_time} - lane.prior_time,
        std::max<int64_t>(1, spacing / 4), spacing * 4);
    // Donor's damped same-proof retarget formula in an unbounded domain.
    // Avoid the legacy fixed-width multiply, and round compact once.
    const int64_t n = policy.retarget_intervals;
    Wide target = WideTarget(ArithToUint256(*prior));
    target *= (n - 1) * spacing + 2 * elapsed;
    target /= (n + 1) * spacing;
    target = std::max(Wide{1}, std::min(target, WideTarget(limit)));
    const auto result = Compact(target);
    if (!DeriveTarget(result, limit)) return {};
    return result;
}
} // namespace

std::optional<HybridPolicy> FoundingHybridPolicy(const Consensus::Params& params)
{
    if (!params.founding_adaptive) return OperationalRegtestPolicy(params);
    // Never turn an isolated fixture into an adaptive production profile.
    if (!params.founding_issuance_limits ||
        !MatchesProductionLimits(*params.founding_issuance_limits) ||
        !params.founding_genesis || !params.founding_shield ||
        !params.founding_shield->Valid() || params.fPowNoRetargeting ||
        params.fPowAllowMinDifficultyBlocks || params.hashGenesisBlock.IsNull() ||
        params.hashGenesisBlock == uint256{regtest::BLOCK_ID} ||
        params.randomx_activation_height != 1 ||
        params.randomx_seed_epoch_length != RANDOMX_SEED_EPOCH_BLOCKS ||
        params.nPowTargetSpacing != TARGET_BLOCK_SECONDS ||
        params.founding_development_script == std::vector<unsigned char>{OP_2}) return {};
    const auto& adaptive = *params.founding_adaptive;
    const auto& genesis=*params.founding_genesis;
    if (genesis.seed.IsNull() || genesis.seed==uint256{regtest::SEED} ||
        genesis.merkle.IsNull() || genesis.proof.IsNull() ||
        adaptive.max_branch_steps<=0 || adaptive.max_branch_cache_bytes==0 ||
        adaptive.max_branch_cache_bytes>std::numeric_limits<size_t>::max() ||
        adaptive.max_branch_scratch_bytes/4<adaptive.max_branch_cache_bytes) return {};
    HybridPolicy policy{{*params.founding_issuance_limits,
        CScript(params.founding_development_script.begin(),params.founding_development_script.end())},
        params.powLimit, adaptive.stake_limit, adaptive.stake_timestamp_mask,
        adaptive.retarget_intervals, false, true, adaptive.initial_work_bits, adaptive.initial_stake_bits};
    return policy.Valid() ? std::optional<HybridPolicy>{policy} : std::nullopt;
}

std::optional<uint32_t> NextHybridBits(const HybridPolicy& policy,
    const IssuanceRecord& parent, HybridProof proof)
{
    if (!policy.Valid() || !parent.WellFormed() || !parent.hybrid.Tracked() ||
        (proof != HybridProof::Work && proof != HybridProof::Stake)) return {};
    const auto& lane = proof == HybridProof::Work ? parent.hybrid.work : parent.hybrid.stake;
    const auto& limit = proof == HybridProof::Work ? policy.work_limit : policy.stake_limit;
    const auto bits=NextLaneBits(policy, lane, limit, proof, parent.hybrid.stake.count != 0);
    if (!bits || proof!=HybridProof::Stake || !policy.issuance_bounded_stake) return bits;
    // Authenticated branch issuance is a conservative upper bound on every
    // eligible principal. It includes non-stakable issuance too; neither fees
    // nor transfers create new coins. Never use local wallet balances or a
    // current UTXO scan to determine a consensus target.
    if (!ValidIssued(parent.issued,policy.reward.limits,parent.height)) return {};
    Atoms issued=0;
    for (const auto value:{parent.issued.mining,parent.issued.staking,
            parent.issued.development,parent.issued.migration,parent.issued.restitution}) {
        const auto sum=xnuva::amount::CheckedAdd(issued,value,MAX_LIFETIME_ATOMS);
        if (!sum) return {};
        issued=*sum;
    }
    const Wide max=(Wide{1}<<256)-1;
    const Wide safe=max/std::max(issued,MINIMUM_STAKE_ATOMS);
    const auto candidate=DeriveTarget(*bits,limit);
    if (!candidate) return {};
    // Clamp every path including zero/one prior stake samples. Historical
    // targets are decoded against the immutable limit, not today's cap.
    const Wide nominal=WideTarget(ArithToUint256(*candidate));
    const auto bounded=Compact(std::min(nominal,safe));
    if (!DeriveTarget(bounded,limit)) return {};
    return bounded;
}

std::optional<uint32_t> NextHeaderWorkBits(const HybridPolicy& policy, const CBlockIndex& parent)
{
    if (!policy.Valid() || parent.nHeight < 0) return {};
    // Fixed isolated work target is independent of header history.
    if (policy.fixed_work_target)
        return NextLaneBits(policy, ProofLane{}, policy.work_limit, HybridProof::Work, false);
    ProofLane lane;
    const auto* last = parent.m_founding_last_work;
    if (parent.nHeight > 0 && !last) return {};
    if (last) {
        if (last->nHeight <= 0 || !last->pprev || DeclaresStake(last->nVersion)) return {};
        lane.count = 1;
        lane.last_bits = last->nBits;
        lane.last_time = last->nTime;
        if (const auto* prior = last->pprev->m_founding_last_work) {
            if (prior->nHeight <= 0 || prior->nHeight >= last->nHeight ||
                DeclaresStake(prior->nVersion)) return {};
            lane.count = 2; // only zero, one, or at least two samples matter
            lane.prior_time = prior->nTime;
        }
    }
    return NextLaneBits(policy, lane, policy.work_limit, HybridProof::Work, parent.m_founding_seen_stake);
}

std::optional<HybridHistory> DeriveVerifiedHistory(const HybridPolicy& policy,
    const IssuanceRecord& parent, const CBlockHeader& header,
    const std::optional<COutPoint>& stake_kernel)
{
    if (!parent.WellFormed() || parent.height == std::numeric_limits<int>::max() ||
        header.hashPrevBlock != parent.block || header.nTime == 0) return {};
    const auto proof = DeclaresStake(header.nVersion) ? HybridProof::Stake : HybridProof::Work;
    if ((proof == HybridProof::Stake) != stake_kernel.has_value()) return {};
    if (stake_kernel && stake_kernel->IsNull()) return {};
    const auto bits = NextHybridBits(policy, parent, proof);
    if (!bits || *bits != header.nBits) return {};
    HybridHistory next = parent.hybrid;
    next.proof = static_cast<uint8_t>(proof);
    const auto id = header.GetHash();
    auto& lane = proof == HybridProof::Work ? next.work : next.stake;
    if (lane.count == std::numeric_limits<uint64_t>::max()) return {};
    ++lane.count;
    lane.prior_time = lane.last_time;
    lane.last_time = header.nTime;
    lane.last_bits = header.nBits;
    lane.last_block = id;
    if (proof == HybridProof::Work) {
        const auto credit = GetBlockProof(header);
        const auto old_work = UintToArith256(next.proven_work);
        const auto total = old_work + credit;
        if (credit == 0 || total <= old_work) return {};
        next.proven_work = ArithToUint256(total);
    }
    // Preserve shared modifier construction; bind a stake modifier to its
    // validated kernel transaction id, never to an unverified header.
    next.modifier = NextStakeModifier(stake_kernel ? stake_kernel->hash.ToUint256() : id,
        parent.hybrid.modifier);
    if (!next.Follows(parent.hybrid, parent.height + 1, id)) return {};
    return next;
}

std::optional<int> CompareHybridCandidates(const IssuanceRecord& a,
    const IssuanceRecord& b)
{
    if (!a.WellFormed() || !b.WellFormed() ||
        !a.hybrid.Tracked() || !b.hybrid.Tracked()) return {};
    const auto& aa=a.height==0?a.block:a.hybrid.work.last_block;
    const auto& ba=b.height==0?b.block:b.hybrid.work.last_block;
    return CompareFoundingOrder(UintToArith256(a.hybrid.proven_work),aa,a.height,a.block,
        UintToArith256(b.hybrid.proven_work),ba,b.height,b.block);
}

std::optional<HybridCandidate> CheckHybridCandidate(const HybridPolicy& policy,
    const Consensus::Params& params, const CBlockIndex& parent,
    const CCoinsViewCache& parent_view, const CBlock& block,
    const CBlockUndo& undo, std::span<const unsigned char> stake_signature, HybridProofFailure* failure)
{
    AssertLockHeld(cs_main);
    if (failure) *failure=HybridProofFailure::Unclassified;
    if ((params.founding_adaptive && !FoundingHybridPolicy(params)) ||
        !policy.Valid() || !parent.phashBlock ||
        parent.nHeight == std::numeric_limits<int>::max() ||
        (!parent.IsValid(BLOCK_VALID_SCRIPTS) &&
         !(parent.nHeight==0 && parent.GetBlockHash()==params.hashGenesisBlock &&
           parent.IsValid(BLOCK_VALID_TRANSACTIONS))) ||
        params.randomx_activation_height != 1 ||
        params.randomx_seed_epoch_length != RANDOMX_SEED_EPOCH_BLOCKS ||
        params.powLimit != policy.work_limit ||
        parent_view.GetBestBlock() != parent.GetBlockHash() ||
        block.hashPrevBlock != parent.GetBlockHash() ||
        block.GetBlockTime() <= parent.GetMedianTimePast() ||
        block.vtx.empty()) return {};
    const auto issuance = parent_view.GetIssuanceAt(parent.GetBlockHash());
    if (!issuance || !ParentMatches(*issuance, parent)) return {};
    for (const auto& tx : block.vtx) if (!tx) return {};
    bool mutated{false};
    if (BlockMerkleRoot(block, &mutated) != block.hashMerkleRoot || mutated) return {};
    const auto proof = DeclaresStake(block.nVersion) ? HybridProof::Stake : HybridProof::Work;
    const auto expected = NextHybridBits(policy, *issuance, proof);
    if (!expected || block.nBits != *expected) return {};
    IssuanceRecord record;
    std::vector<CAmount> eligibility;
    std::optional<COutPoint> kernel;
    if (proof == HybridProof::Work) {
        if (!stake_signature.empty()) return {};
        // Always calculate the actual contextual RandomX proof. No synthetic
        // digest injection or Scrypt fallback in this admission adapter.
        const auto digest = xnuva::consensus_pow::CalculateContextualPoWHash(block, &parent, params);
        if (!digest) {
            if (failure) *failure=HybridProofFailure::LocalProvider;
            return {};
        }
        if (!CheckProofOfWorkImpl(*digest, block.nBits, params)) {
            if (failure) *failure=HybridProofFailure::InvalidWork;
            return {};
        }
        const auto reward = AccountWorkBlock(policy.reward, *issuance, block, parent.nHeight+1, undo);
        if (!reward) return {};
        record = reward->record;
        eligibility = reward->eligible;
    } else {
        if (stake_signature.empty()) return {};
        const auto reward = CheckStakeCandidate(
            StakePolicy{policy.reward, policy.stake_limit, policy.stake_timestamp_mask, params.founding_shield},
            parent, parent_view, *issuance, block, undo, issuance->hybrid.modifier,
            *expected, stake_signature, params.hashGenesisBlock,failure);
        if (!reward) return {};
        record = reward->record;
        eligibility = reward->eligible;
        kernel = reward->kernel;
    }
    const auto history = DeriveVerifiedHistory(policy, *issuance, block, kernel);
    if (!history) return {};
    record.hybrid = *history;
    if (!record.StorageFollows(*issuance)) return {};
    return HybridCandidate{proof, record, proof == HybridProof::Work ? size_t{0} : size_t{1},
        std::move(eligibility)};
}
} // namespace xnuva::founding
