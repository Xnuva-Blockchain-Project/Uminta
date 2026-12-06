// XNUVA parameter-driven proof-of-work hash dispatch.
// DO NOT RELEASE — NO RANDOMX ACTIVATION.
//
// Algorithm and seed must come from independently
// verified consensus context, not untrusted input.
//
// This interface only calculates a hash.
// It does not verify difficulty or accept blocks.

#ifndef XNUVA_CONSENSUS_POW_HASH_DISPATCH_H
#define XNUVA_CONSENSUS_POW_HASH_DISPATCH_H

#include <consensus/pow/pow_algorithm.h>
#include <crypto/pow/randomx.h>

#include <primitives/block.h>
#include <uint256.h>

#include <optional>

namespace xnuva::consensus_pow {

inline std::optional<uint256> CalculatePoWHash(
    const CBlockHeader& header,
    std::optional<PoWAlgorithm> algorithm,
    const std::optional<uint256>& seed_block_id)
{
    if (!algorithm.has_value()) {
        return std::nullopt;
    }

    switch (*algorithm) {
    case PoWAlgorithm::Scrypt:
        // Preserve the existing historical function.
        return header.GetPoWHash();

    case PoWAlgorithm::RandomX:
        // Fail closed if consensus seed is absent.
        if (!seed_block_id.has_value()) {
            return std::nullopt;
        }

        // Reuse pinned modular RandomX V2 adapter.
        // Exceptions propagate; never fall back.
        return xnuva::pow::RandomXHeaderHashV2(
            header, *seed_block_id);
    }

    return std::nullopt;
}

} // namespace xnuva::consensus_pow

#endif // XNUVA_CONSENSUS_POW_HASH_DISPATCH_H
