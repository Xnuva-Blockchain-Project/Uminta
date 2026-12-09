// XNUVA contextual proof-of-work hashing.
#ifndef XNUVA_CONSENSUS_POW_CONTEXTUAL_HASH_H
#define XNUVA_CONSENSUS_POW_CONTEXTUAL_HASH_H

#include <consensus/pow/pow_algorithm.h>
#include <consensus/pow/pow_hash_dispatch.h>

#include <chain.h>
#include <consensus/params.h>
#include <primitives/block.h>
#include <sync.h>

#include <limits>
#include <optional>

namespace xnuva::consensus_pow {

// Stored-history mode is ONLY for exact, previously connected disk blocks.
// It does not establish eligibility for active-chain admission.
enum class PoWContext { LiveAdmission, StoredHistory };

inline std::optional<uint256> CalculateContextualPoWHash(
    const CBlockHeader& header,
    const CBlockIndex* parent,
    const Consensus::Params& params,
    PoWContext context = PoWContext::LiveAdmission)
    EXCLUSIVE_LOCKS_REQUIRED(cs_main)
{
    AssertLockHeld(cs_main);

    if (!parent || !parent->phashBlock)
        return std::nullopt;

    if (parent->nHeight < 0 ||
        parent->nHeight == std::numeric_limits<int>::max())
        return std::nullopt;

    if (header.hashPrevBlock != parent->GetBlockHash())
        return std::nullopt;

    const auto tree_checked = [context](const CBlockIndex& entry) EXCLUSIVE_LOCKS_REQUIRED(cs_main) {
        // Administrative invalidation preserves the previously achieved
        // validation level. Historical reading still recomputes the proof.
        return context == PoWContext::StoredHistory
            ? (entry.nStatus & BLOCK_VALID_MASK) >= BLOCK_VALID_TREE
            : entry.IsValid(BLOCK_VALID_TREE);
    };
    if (!tree_checked(*parent))
        return std::nullopt;

    const int height = parent->nHeight + 1;
    const auto algorithm = SelectPoWAlgorithm(height, params);

    if (!algorithm)
        return std::nullopt;

    if (*algorithm == PoWAlgorithm::Scrypt)
        return CalculatePoWHash(
            header, algorithm, std::nullopt);

    const auto seed_height = RandomXSeedHeight(height, params);
    if (!seed_height || *seed_height > parent->nHeight)
        return std::nullopt;

    const CBlockIndex* ancestor =
        parent->GetAncestor(static_cast<int>(*seed_height));

    if (!ancestor || !ancestor->phashBlock ||
        !tree_checked(*ancestor))
        return std::nullopt;

    return CalculatePoWHash(
        header, algorithm, ancestor->GetBlockHash());
}

} // namespace xnuva::consensus_pow

#endif
