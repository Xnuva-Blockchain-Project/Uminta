// SPDX-License-Identifier: MIT
// Offline development genesis candidate solver, not a network activation.
#include <kernel/founding_genesis.h>
#include <arith_uint256.h>
#include <crypto/pow/randomx.h>
#include <uint256.h>
#include <cstdint>
#include <iostream>
#include <limits>
#include <stdexcept>

int main()
{
    try {
        // Fixed isolated fixture time; not a mainnet launch timestamp.
        constexpr std::uint32_t timestamp = 1796515200;
        constexpr std::uint32_t bits = 0x207fffff;
        // SHA256 of ASCII "Uminta/Profundus/regtest/genesis/RandomX-v2".
        // Display hex is reversed relative to raw key bytes, as uint256 requires.
        const uint256 seed{"2f9475f4543ada6e5bb92a9d9d914de0f57d58a387907bec6c5c0b3e753cca3a"};
        auto block = xnuva::founding::ConstructGenesis(timestamp, bits, 0);
        if (block.hashMerkleRoot != uint256{"c9f72ebd8c0c10b4daa4500031861ba71082f6216f2fc4c747e5b398aee7ecf7"} ||
            block.GetHash() != uint256{"f6a04b942988f723eb75d4d39e32220b33401ffcf48594773460dc19f6aa7d2f"}) {
            throw std::runtime_error("Independent serialization reference mismatch");
        }
        arith_uint256 target;
        bool negative=false, overflow=false;
        target.SetCompact(bits, &negative, &overflow);
        if (negative || overflow || target == arith_uint256{}) {
            throw std::runtime_error("Invalid development target");
        }
        // Bound the diagnostic search. Never silently change time or target.
        for (std::uint32_t nonce = 0; nonce < 65536; ++nonce) {
            block.nNonce = nonce;
            const auto digest = xnuva::pow::RandomXHeaderHashV2(block, seed);
            if (UintToArith256(digest) > target) continue;
            // Recompute using a new independent light-hasher instance.
            const std::span<const unsigned char> bytes{seed.data(), seed.size()};
            xnuva::pow::RandomXLightHasher reference{std::as_bytes(bytes)};
            if (reference.HashHeader(block) != digest) {
                throw std::runtime_error("Cached/uncached proof mismatch");
            }
            std::cout << "DEVELOPMENT REGTEST CANDIDATE ONLY\n"
                      << "time=" << timestamp << "\n"
                      << "bits=207fffff\n"
                      << "nonce=" << nonce << "\n"
                      << "merkle=" << block.hashMerkleRoot.GetHex() << "\n"
                      << "block_id=" << block.GetHash().GetHex() << "\n"
                      << "randomx_proof=" << digest.GetHex() << "\n"
                      << "seed_display=" << seed.GetHex() << "\n";
            return 0;
        }
        throw std::runtime_error("Development genesis search exhausted");
    } catch (const std::exception& e) {
        std::cerr << "FAIL: " << e.what() << '\n';
        return 1;
    }
}
