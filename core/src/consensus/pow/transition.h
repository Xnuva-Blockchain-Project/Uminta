// SPDX-License-Identifier: MIT
// Parameter-only PoW transition mechanism; no currency or network defaults.
#ifndef XNUVA_CONSENSUS_POW_TRANSITION_H
#define XNUVA_CONSENSUS_POW_TRANSITION_H
#include <cstdint>
#include <optional>

namespace xnuva::consensus_pow {

enum class PoWAlgorithm {
    Scrypt,
    RandomX
};

inline constexpr std::optional<PoWAlgorithm> SelectPoWAlgorithm(
    int height, int activation_height, int seed_epoch_length) noexcept
{
    if (height < 0) return std::nullopt;

    const int activation = activation_height;

    if (activation == -1) return PoWAlgorithm::Scrypt;

    if (activation <= 0 ||
        seed_epoch_length <= 0)
        return std::nullopt;

    return height < activation
        ? PoWAlgorithm::Scrypt
        : PoWAlgorithm::RandomX;
}

inline constexpr std::optional<std::int64_t> RandomXSeedHeight(
    int height, int activation_height, int seed_epoch_length) noexcept
{
    if (SelectPoWAlgorithm(height, activation_height, seed_epoch_length) !=
        PoWAlgorithm::RandomX)
        return std::nullopt;

    const std::int64_t activation =
        activation_height;
    const std::int64_t epoch_length =
        seed_epoch_length;
    const std::int64_t relative =
        static_cast<std::int64_t>(height) - activation;

    const std::int64_t seed =
        activation - 1 +
        (relative / epoch_length) * epoch_length;

    if (seed < 0 || seed >= height)
        return std::nullopt;

    return seed;
}

} // namespace xnuva::consensus_pow

#endif
