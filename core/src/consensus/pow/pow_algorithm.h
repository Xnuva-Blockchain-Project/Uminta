// XNUVA parameter-driven proof-of-work algorithm selection.
#ifndef XNUVA_CONSENSUS_POW_ALGORITHM_H
#define XNUVA_CONSENSUS_POW_ALGORITHM_H

#include <consensus/params.h>
#include <consensus/pow/transition.h>

#include <cstdint>
#include <optional>

namespace xnuva::consensus_pow {

inline std::optional<PoWAlgorithm> SelectPoWAlgorithm(
    int height, const Consensus::Params& params) noexcept
{
    return SelectPoWAlgorithm(height, params.randomx_activation_height,
                             params.randomx_seed_epoch_length);
}

inline std::optional<std::int64_t> RandomXSeedHeight(
    int height, const Consensus::Params& params) noexcept
{
    return RandomXSeedHeight(height, params.randomx_activation_height,
                             params.randomx_seed_epoch_length);
}

} // namespace xnuva::consensus_pow

#endif
