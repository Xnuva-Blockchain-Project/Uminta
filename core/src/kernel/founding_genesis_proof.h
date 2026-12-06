// SPDX-License-Identifier: MIT
// Native verification of the isolated development genesis vector.
// Never use this function as a mainnet genesis or a general PoW exemption.
#pragma once
#include <kernel/founding_genesis.h>
#include <kernel/regtest_genesis_vector.h>
#include <arith_uint256.h>
#include <crypto/pow/randomx.h>
#include <uint256.h>

namespace xnuva::founding {
inline bool MatchesRegtestGenesis(const CBlockHeader& header)
{
    return header.nVersion == 1 && header.hashPrevBlock.IsNull() &&
           header.nTime == regtest::TIME && header.nBits == regtest::BITS &&
           header.nNonce == regtest::NONCE &&
           header.hashMerkleRoot == uint256{regtest::MERKLE} &&
           header.GetHash() == uint256{regtest::BLOCK_ID};
}
inline bool VerifyRegtestGenesisProof(const CBlockHeader& header)
{
    if (!MatchesRegtestGenesis(header)) return false;
    bool negative = false, overflow = false;
    arith_uint256 target;
    target.SetCompact(regtest::BITS, &negative, &overflow);
    if (negative || overflow || target == arith_uint256{}) return false;
    const auto digest = xnuva::pow::RandomXHeaderHashV2(header, uint256{regtest::SEED});
    return digest == uint256{regtest::PROOF} && UintToArith256(digest) <= target;
}
} // namespace xnuva::founding
