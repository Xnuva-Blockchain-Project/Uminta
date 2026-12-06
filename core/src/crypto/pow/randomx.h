// XNUVA RandomX v2 hashing adapter; chain-specific activation is external.
// Rebuild all internal consumers together when migrating the C++ namespace.
#ifndef XNUVA_CRYPTO_POW_RANDOMX_H
#define XNUVA_CRYPTO_POW_RANDOMX_H

#include <uint256.h>

#include <cstddef>
#include <memory>
#include <span>
#include <stop_token>
#include <stdexcept>

class CBlockHeader;

namespace xnuva::pow {

// RandomX v2 uses a consensus-defining variant. This code deliberately uses
// XNUVA's pinned RandomX source, not an unversioned system librandomx.
// The VM is light-mode; miners will need an independently tested fast path.
class RandomXLightHasher {
public:
    explicit RandomXLightHasher(std::span<const std::byte> seed_key);
    ~RandomXLightHasher();
    RandomXLightHasher(const RandomXLightHasher&) = delete;
    RandomXLightHasher& operator=(const RandomXLightHasher&) = delete;

    uint256 Hash(std::span<const std::byte> input) const;
    uint256 HashHeader(const CBlockHeader& header) const;

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

class MiningPreparationCancelled : public std::runtime_error {
public:
    MiningPreparationCancelled(): std::runtime_error("RandomX mining preparation cancelled") {}
};

// Optional full-memory RandomX V2 adapter for mining.
// Ordinary block validation continues to use RandomXLightHasher.
class RandomXFullHasher {
public:
    explicit RandomXFullHasher(
        std::span<const std::byte> seed_key,
        std::size_t worker_count = 1);
    // Explicit accelerated mining path; validation and portable callers unchanged.
    RandomXFullHasher(std::span<const std::byte> seed_key,
                      std::size_t worker_count, std::stop_token stop);
    ~RandomXFullHasher();

    RandomXFullHasher(const RandomXFullHasher&) = delete;
    RandomXFullHasher& operator=(const RandomXFullHasher&) = delete;

    uint256 HashHeader(const CBlockHeader& header) const;

    uint256 HashHeaderForWorker(
        std::size_t worker_index,
        const CBlockHeader& header) const;

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

// Reference helper for deterministic unit vectors; inefficient for mining.
// The seed key is explicit; chain-specific seed selection is external.
uint256 RandomXHashV2(std::span<const std::byte> input,
                     std::span<const std::byte> seed_key);

uint256 RandomXHeaderHashV2(const CBlockHeader& header,
                           const uint256& seed_block_id);

} // namespace xnuva::pow

#endif // XNUVA_CRYPTO_POW_RANDOMX_H
