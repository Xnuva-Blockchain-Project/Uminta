// SPDX-License-Identifier: MIT
// Native founding candidate using Xnuva-Proof-of-Stake-Engine (pinned by CMake).
// No historical Hopium timestamp exceptions, monetary parameters or legacy
// fixed-width target multiplication. Not a network wire format or admission path.
#pragma once
#include <chain.h>
#include <coins.h>
#include <consensus/founding_reward.h>
#include <consensus/params.h>
#include <pubkey.h>
#include <xnuva/pos.hpp>

namespace xnuva::founding {
// Unknown failures remain local; never assume a provider failure is a bad proof.
enum class HybridProofFailure { Unclassified, LocalProvider, InvalidAuthorization, InvalidWork };
struct StakePolicy {
    WorkRewardPolicy reward;
    uint256 target_limit;
    uint32_t timestamp_mask;
    std::optional<Consensus::Params::FoundingShieldParams> shield{};
};
struct StakeCandidate {
    IssuanceRecord record;
    std::vector<CAmount> eligible;
    COutPoint kernel;
};
// Explicit independent candidate marker binds the coinstake signature to the
// parent, height, block time and expected target. Detached block signature
// additionally binds every transaction via the header merkle commitment.
// The final serialized proof type and Quantum Shield format remain separate.
CScript StakeMarker(const CBlockHeader& header, int height);
std::optional<StakeCandidate> CheckStakeCandidate(
    const StakePolicy& policy, const CBlockIndex& parent,
    const CCoinsViewCache& parent_view, const IssuanceRecord& issuance,
    const CBlock& block, const CBlockUndo& undo,
    const uint256& authenticated_modifier, uint32_t expected_bits,
    std::span<const unsigned char> block_signature, const uint256& genesis=uint256{},
    HybridProofFailure* failure=nullptr);
bool StakeKernelMeetsTarget(const xnuva::pos::Kernel& kernel,
    uint32_t bits, const uint256& target_limit, CAmount eligible);
// Disk/framing check only: authenticates the header against its declared
// principal key, not UTXO eligibility. Full parent-view check remains required.
bool IsProtectedStakeScript(const CScript& script);
uint256 ProtectedStakeHeaderDigest(const uint256& genesis,const CBlockHeader& block);
enum class StakeSignatureStatus { Valid, Invalid, LocalError };
StakeSignatureStatus CheckStoredStakeSignatureStatus(const CBlock& block,const uint256& genesis);
bool CheckStoredStakeSignature(const CBlock& block,const uint256& genesis=uint256{});
std::span<const unsigned char> StoredStakeSignature(const CBlock& block);
uint256 NextStakeModifier(const uint256& kernel, const uint256& previous);
} // namespace xnuva::founding
