// XNUVA core adapter for contextual RandomX seed tracking.
// SPDX-License-Identifier: MIT
#ifndef XNUVA_CONSENSUS_POW_SEED_TRACKER_H
#define XNUVA_CONSENSUS_POW_SEED_TRACKER_H

#include <consensus/pow/pow_algorithm.h>
#include <consensus/pow/seed_tracker.h>
#include <consensus/params.h>
#include <primitives/block.h>
#include <uint256.h>

namespace xnuva::consensus_pow {

struct CoreSeedContext {
    using Params = Consensus::Params;
    static const uint256& Previous(const CBlockHeader& header) noexcept
    {
        return header.hashPrevBlock;
    }
    static uint256 HashOf(const CBlockHeader& header)
    {
        return header.GetHash();
    }
    static std::optional<PoWAlgorithm> Select(int height, const Params& params) noexcept
    {
        return SelectPoWAlgorithm(height, params);
    }
    static std::optional<std::int64_t> SeedHeight(int height, const Params& params) noexcept
    {
        return RandomXSeedHeight(height, params);
    }
};

class RandomXSeedTracker : public BasicSeedTracker<uint256, CBlockHeader, CoreSeedContext> {};

} // namespace xnuva::consensus_pow
#endif
