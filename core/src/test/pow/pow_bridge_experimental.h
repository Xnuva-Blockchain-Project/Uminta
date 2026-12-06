#ifndef XNUVA_TEST_POW_BRIDGE_H
#define XNUVA_TEST_POW_BRIDGE_H

#include <consensus/pow/pow_hash_dispatch.h>
#include <test/pow/pow_seed_resolver_experimental.h>

#include <chain.h>
#include <primitives/block.h>
#include <sync.h>

#include <limits>
#include <optional>

namespace xnuva::pow_test {

// EXPERIMENTAL REFERENCE ONLY.
//
// This computes a PoW hash. It does not decide
// block acceptance or validate the difficulty.
//
// The policy is supplied explicitly by test code.
// It is not a mainnet activation parameter.
inline std::optional<uint256> ResolveAndHash(
    const CBlockHeader& candidate,
    const CBlockIndex* parent,
    const Policy& policy)
    EXCLUSIVE_LOCKS_REQUIRED(cs_main)
{
    AssertLockHeld(cs_main);

    if (!parent || !parent->phashBlock)
        return std::nullopt;

    if (parent->nHeight < 0 ||
        parent->nHeight ==
            std::numeric_limits<int>::max())
        return std::nullopt;

    if (!parent->IsValid(BLOCK_VALID_TREE))
        return std::nullopt;

    if (candidate.hashPrevBlock !=
        parent->GetBlockHash())
        return std::nullopt;

    const int height = parent->nHeight + 1;
    const auto algorithm = Select(height, policy);

    if (!algorithm)
        return std::nullopt;

    if (*algorithm == Algorithm::Scrypt) {
        return xnuva::consensus_pow::CalculatePoWHash(
            candidate,
            xnuva::consensus_pow::PoWAlgorithm::Scrypt,
            std::nullopt);
    }

    if (*algorithm == Algorithm::RandomX) {
        const auto seed =
            ResolveSeed(candidate, parent, policy);

        if (!seed)
            return std::nullopt;

        return xnuva::consensus_pow::CalculatePoWHash(
            candidate,
            xnuva::consensus_pow::PoWAlgorithm::RandomX,
            seed);
    }

    return std::nullopt;
}

} // namespace xnuva::pow_test

#endif
