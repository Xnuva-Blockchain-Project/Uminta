// SPDX-License-Identifier: MIT
// Adapted from Asveru native parent-view staking adapter at
// ffe6c1d9c6968cf5319c157cfae1ee9950ab9524. No live activation.
#include <consensus/founding_stake.h>
#include <consensus/merkle.h>
#include <consensus/founding_producer.h>
#include <hash.h>
#ifdef XNUVA_ENABLE_QUANTUMSHIELD
#include <node/profundus_adapter.h>
#include <memory>
#endif
#include <consensus/validation.h>
#include <arith_uint256.h>
#include <pow.h>
#include <script/interpreter.h>
#include <boost/multiprecision/cpp_int.hpp>
#include <algorithm>
#include <limits>

namespace xnuva::founding {
namespace {
xnuva::pos::Hash Bytes(const uint256& id) {
    xnuva::pos::Hash bytes{};
    std::copy(id.begin(), id.end(), bytes.begin());
    return bytes;
}
boost::multiprecision::cpp_int Numeric(const xnuva::pos::Hash& bytes) {
    boost::multiprecision::cpp_int result{0};
    for (auto it = bytes.rbegin(); it != bytes.rend(); ++it) {
        result <<= 8;
        result |= *it;
    }
    return result;
}
std::optional<CPubKey> StakeKey(const CScript& script) {
    // Narrow, explicit classical P2PK candidate. Final protected-output
    // eligibility and mandatory Quantum Shield authentication are unresolved.
    auto it = script.begin();
    opcodetype opcode;
    std::vector<unsigned char> key;
    if (!script.GetOp(it, opcode, key) || key.size() != 33 ||
        !script.GetOp(it, opcode) || opcode != OP_CHECKSIG || it != script.end()) return {};
    CPubKey pub(key);
    if (!pub.IsFullyValid() || !pub.IsCompressed()) return {};
    return pub;
}
}

std::span<const unsigned char> StoredStakeSignature(const CBlock& block)
{
    return {reinterpret_cast<const unsigned char*>(block.stake_signature.data()),block.stake_signature.size()};
}

bool IsProtectedStakeScript(const CScript& script)
{
    return script.size()==34 && script[0]==OP_2 && script[1]==32;
}

uint256 ProtectedStakeHeaderDigest(const uint256& genesis,const CBlockHeader& block)
{
    // Candidate header authorization is separate from ordinary input signing.
    // The header merkle root also commits the coinbase witness commitment.
    return (HashWriter{} << std::string{"UMTA-PROTECTED-STAKE-HEADER-V1"} <<
        genesis << block.GetHash()).GetHash();
}

namespace {
StakeSignatureStatus CheckProtectedHeader(const CBlock& block,const CScript& principal,
    const uint256& genesis,std::span<const unsigned char> signature)
{
    using S=StakeSignatureStatus;
#ifdef XNUVA_ENABLE_QUANTUMSHIELD
    using namespace profundus;
    static_assert(PROTECTED_STAKE_WITNESS_BYTES==tx::WITNESS_BYTES);
    // No activation on unapproved networks or an unspecified chain domain.
    if (genesis.IsNull() || !IsProtectedStakeScript(principal) ||
        signature.size()!=tx::WITNESS_BYTES || !CheckFoundingWitness(block)) return S::Invalid;
    try {
        const auto match=tx::matches_output({principal.data()+2,32},signature);
        if (match==tx::Result::operational_error) return S::LocalError;
        if (match!=tx::Result::ok) return S::Invalid;
        const auto witness=tx::parse_witness(signature);
        if (!witness) return S::Invalid;
        std::unique_ptr<secp256k1_context,decltype(&secp256k1_context_destroy)>
            classical(secp256k1_context_create(SECP256K1_CONTEXT_NONE),secp256k1_context_destroy);
        pq::Provider provider;
        const auto digest=ProtectedStakeHeaderDigest(genesis,block);
        const validation::VerificationTask task{Bytes(digest),*witness};
        switch (validation::verify_task(Bytes(genesis),task,classical.get(),&provider)) {
        case validation::Result::protected_inputs_valid: return S::Valid;
        case validation::Result::invalid_signature_or_key:
        case validation::Result::malformed: return S::Invalid;
        default: return S::LocalError;
        }
    } catch (...) { return S::LocalError; }
#else
    return S::LocalError;
#endif
}
}

StakeSignatureStatus CheckStoredStakeSignatureStatus(const CBlock& block,const uint256& genesis)
{
    using S=StakeSignatureStatus;
    if (!DeclaresStake(block.nVersion) || block.vtx.size()<2 || !block.vtx[1] ||
        block.vtx[1]->vout.size()<3 || block.stake_signature.empty() ||
        block.stake_signature.size()>PROTECTED_STAKE_WITNESS_BYTES) return S::Invalid;
    for (const auto& tx:block.vtx) if (!tx) return S::Invalid;
    bool mutated=false;
    if (BlockMerkleRoot(block,&mutated)!=block.hashMerkleRoot || mutated) return S::Invalid;
    const auto& principal=block.vtx[1]->vout[1].scriptPubKey;
    const auto sig=StoredStakeSignature(block);
    if (IsProtectedStakeScript(principal)) return CheckProtectedHeader(block,principal,genesis,sig);
    const auto key=StakeKey(principal);
    return sig.size()<=72 && key && key->Verify(block.GetHash(),std::vector<unsigned char>(sig.begin(),sig.end()))
        ? S::Valid : S::Invalid;
}

bool CheckStoredStakeSignature(const CBlock& block,const uint256& genesis)
{
    return CheckStoredStakeSignatureStatus(block,genesis)==StakeSignatureStatus::Valid;
}

CScript StakeMarker(const CBlockHeader& header, int height)
{
    const std::vector<unsigned char> domain{'U','M','T','A','-','S','T','A','K','E','-','V','1'};
    return CScript() << OP_RETURN << domain
        << std::vector<unsigned char>(header.hashPrevBlock.begin(), header.hashPrevBlock.end())
        << int64_t{height} << int64_t{header.nTime} << int64_t{header.nBits};
}

uint256 NextStakeModifier(const uint256& kernel, const uint256& previous)
{
    const auto bytes = xnuva::pos::modifier(Bytes(kernel), Bytes(previous));
    uint256 result;
    std::copy(bytes.begin(), bytes.end(), result.begin());
    return result;
}

bool StakeKernelMeetsTarget(const xnuva::pos::Kernel& kernel,
    uint32_t bits, const uint256& target_limit, CAmount eligible)
{
    if (eligible < MINIMUM_STAKE_ATOMS || !MoneyRange(eligible) ||
        kernel.time < kernel.origin_time) return false;
    const auto target = DeriveTarget(bits, target_limit);
    if (!target || target->GetCompact() != bits) return false;
    // The pinned legacy engine uses a uint256 product which can wrap. Reuse
    // its exact digest, but multiply in an unbounded integer domain. Reject
    // a target policy whose weighted threshold exceeds the hash space.
    // Atomic-unit weighting is a candidate rule, not a final mainnet limit.
    const boost::multiprecision::cpp_int weighted = Numeric(Bytes(ArithToUint256(*target))) * eligible;
    const boost::multiprecision::cpp_int max = (boost::multiprecision::cpp_int{1} << 256) - 1;
    return weighted <= max && Numeric(xnuva::pos::digest(kernel)) <= weighted;
}

std::optional<StakeCandidate> CheckStakeCandidate(
    const StakePolicy& policy, const CBlockIndex& parent,
    const CCoinsViewCache& parent_view, const IssuanceRecord& issuance,
    const CBlock& block, const CBlockUndo& undo,
    const uint256& authenticated_modifier, uint32_t expected_bits,
    std::span<const unsigned char> block_signature, const uint256& genesis, HybridProofFailure* failure)
{
    if (failure) *failure=HybridProofFailure::Unclassified;
    using namespace xnuva::amount;
    if (!policy.reward.Valid() || !parent.phashBlock || parent.nHeight < 0 ||
        parent.nHeight == std::numeric_limits<int>::max() ||
        !issuance.WellFormed() || issuance.block != parent.GetBlockHash() ||
        issuance.height != parent.nHeight || parent_view.GetBestBlock() != issuance.block ||
        block.hashPrevBlock != issuance.block || block.nBits != expected_bits ||
        !xnuva::pos::timestamp(block.nTime, block.nTime, true, policy.timestamp_mask) ||
        block.GetBlockTime() <= parent.GetMedianTimePast() || block.vtx.size() < 2 ||
        undo.vtxundo.size() != block.vtx.size() - 1) return {};
    const int height = parent.nHeight + 1;
    for (const auto& tx : block.vtx) if (!tx) return {};
    bool mutated{false};
    if (BlockMerkleRoot(block, &mutated) != block.hashMerkleRoot || mutated) return {};
    const auto& cb = *block.vtx[0];
    const auto& tx = *block.vtx[1];
    // Candidate representation only: zero unspendable coinbase, one staking
    // input, commitment, unchanged principal, public reward, optional developer.
    if (!cb.IsCoinBase() || cb.vout.empty() || cb.vout.size() > 2 || cb.vout[0].nValue != 0 ||
        !cb.vout[0].scriptPubKey.IsUnspendable() || tx.IsCoinBase() ||
        tx.vin.size() != 1 || tx.vout.size() < 3 || tx.vout.size() > 4 ||
        tx.vout[0].nValue != 0 || tx.vout[0].scriptPubKey != StakeMarker(block, height)) return {};
    if (cb.vout.size()==2 && (GetWitnessCommitmentIndex(block)!=1 || cb.vout[1].nValue!=0)) return {};
    const auto& input = tx.vin[0];
    const auto coin = parent_view.GetCoin(input.prevout);
    if (!coin || !coin->ValidStakeEligibility() ||
        coin->stake_eligible < MINIMUM_STAKE_ATOMS ||
        int64_t{height} - coin->nHeight < STAKE_MATURITY_BLOCKS ||
        coin->nHeight > static_cast<uint32_t>(parent.nHeight)) return {};
    if (undo.vtxundo[0].vprevout.size() != 1) return {};
    const auto& spent = undo.vtxundo[0].vprevout[0];
    if (spent.out != coin->out || spent.nHeight != coin->nHeight ||
        spent.fCoinBase != coin->fCoinBase || spent.stake_eligible != coin->stake_eligible) return {};
    const auto* origin = parent.GetAncestor(static_cast<int>(coin->nHeight));
    if (!origin || tx.vout[1] != coin->out || tx.vout[1].scriptPubKey == policy.reward.development_script ||
        tx.vout[2].scriptPubKey == policy.reward.development_script ||
        tx.vout[2].scriptPubKey.IsUnspendable()) return {};
    if (IsProtectedStakeScript(coin->out.scriptPubKey)) {
#ifdef XNUVA_ENABLE_QUANTUMSHIELD
        // Authenticate the actual parent UTXO, entire coinstake and the
        // witness-committed header with both keys. No classical fallback.
        if (tx.vout[2].scriptPubKey!=coin->out.scriptPubKey) return {};
        const auto header_status=CheckProtectedHeader(block,coin->out.scriptPubKey,genesis,block_signature);
        if (header_status!=StakeSignatureStatus::Valid) {
            if (failure) *failure=header_status==StakeSignatureStatus::LocalError?
                HybridProofFailure::LocalProvider:HybridProofFailure::InvalidAuthorization;
            return {};
        }
        const auto rules=profundus::core_adapter::NativeShieldBudget(policy.shield);
        if (!rules) {
            if (failure) *failure=HybridProofFailure::LocalProvider;
            return {};
        }
        profundus::core_adapter::CandidateQueue queue(2,0);
        const auto authorization=profundus::core_adapter::CheckCandidate(tx,parent_view,genesis,true,
            *rules,nullptr,nullptr,&queue,profundus::validation::LabEncoding::regtest_v2);
        if (authorization.result!=profundus::validation::Result::protected_inputs_valid) {
            if (failure) *failure=profundus::core_adapter::ClassifyCandidate(authorization.result)==
                profundus::core_adapter::CandidateDisposition::reject_candidate?
                HybridProofFailure::InvalidAuthorization:HybridProofFailure::LocalProvider;
            return {};
        }
#else
        if (failure) *failure=HybridProofFailure::LocalProvider;
        return {};
#endif
    } else {
        const auto key = StakeKey(coin->out.scriptPubKey);
        if (!key) return {};
        // Require an explicit SIGHASH_ALL signature over the complete coinstake.
        auto script_it = input.scriptSig.begin();
        opcodetype opcode;
        std::vector<unsigned char> signature;
        if (!input.scriptSig.GetOp(script_it, opcode, signature) ||
            script_it != input.scriptSig.end() || signature.empty() ||
            signature.back() != SIGHASH_ALL || !input.scriptWitness.IsNull()) return {};
        if (!VerifyScript(input.scriptSig, coin->out.scriptPubKey, &input.scriptWitness,
                SCRIPT_VERIFY_DERSIG | SCRIPT_VERIFY_STRICTENC | SCRIPT_VERIFY_LOW_S,
                TransactionSignatureChecker(&tx, 0, coin->out.nValue, MissingDataBehavior::FAIL))) return {};
        if (block_signature.empty() || block_signature.size() > 72 ||
            !key->Verify(block.GetHash(), std::vector<unsigned char>(block_signature.begin(), block_signature.end()))) return {};
    }
    const xnuva::pos::Kernel kernel{Bytes(authenticated_modifier), origin->nTime,
        Bytes(input.prevout.hash.ToUint256()), input.prevout.n, block.nTime};
    if (!StakeKernelMeetsTarget(kernel, expected_bits, policy.target_limit, coin->stake_eligible)) return {};
    // Actual fees reconstructed from ordinary transaction undo. Full native
    // transaction validation remains mandatory before calling this adapter.
    CAmount fees{0}, eligible_fees{0};
    for (size_t i = 2; i < block.vtx.size(); ++i) {
        const auto& ordinary = *block.vtx[i];
        if (std::any_of(ordinary.vin.begin(), ordinary.vin.end(),
                [&](const CTxIn& in){return in.prevout == input.prevout;})) return {};
        const auto transfer = TransferEligibility(ordinary, undo.vtxundo[i-1].vprevout);
        if (!transfer) return {};
        const auto total = CheckedAdd(fees, transfer->fees, MAX_LIFETIME_ATOMS);
        const auto eligible = CheckedAdd(eligible_fees, transfer->eligible_fees, MAX_LIFETIME_ATOMS);
        if (!total || !eligible || *eligible > *total) return {};
        fees = *total;
        eligible_fees = *eligible;
    }
    CAmount development{0};
    if (tx.vout.size() == 4) {
        if (tx.vout[3].scriptPubKey != policy.reward.development_script || tx.vout[3].nValue <= 0) return {};
        development = tx.vout[3].nValue;
    }
    CAmount output_total{0};
    for (const auto& out : tx.vout) {
        const auto sum = CheckedAdd(output_total, out.nValue, MAX_LIFETIME_ATOMS);
        if (!sum) return {};
        output_total = *sum;
    }
    const auto reward = AccountOrdinary(policy.reward.limits, issuance.issued, height,
        {ProofKind::Stake, fees, tx.vout[2].nValue, development});
    if (!reward) return {};
    const CAmount fee_eligible = eligible_fees - std::min(eligible_fees, reward->development_fees);
    std::vector<CAmount> eligible(tx.vout.size(), 0);
    eligible[1] = coin->stake_eligible;
    eligible[2] = reward->public_subsidy + std::min(fee_eligible, reward->public_fees);
    IssuanceRecord record{block.GetHash(), issuance.block, height, reward->next};
    if (!record.Follows(issuance)) return {};
    return StakeCandidate{record, std::move(eligible), input.prevout};
}
} // namespace xnuva::founding
