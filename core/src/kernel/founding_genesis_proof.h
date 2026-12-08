// SPDX-License-Identifier: MIT
// Native verification of the isolated development genesis vector.
// Never use this function as a mainnet genesis or a general PoW exemption.
#pragma once
#include <kernel/founding_genesis.h>
#include <consensus/params.h>
#include <optional>
#include <kernel/regtest_genesis_vector.h>
#include <kernel/mainnet_identity_candidate.h>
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
// Exact genesis proof shared by header admission, startup and disk reads.
// The old independent fixture remains unchanged. An adaptive chain cannot
// borrow its genesis, seed or proof; no caller-chosen values are accepted.
inline std::optional<uint256> VerifyFoundingGenesisProof(const CBlockHeader& header,
    const Consensus::Params& params)
{
    if (header.GetHash()!=params.hashGenesisBlock || params.hashGenesisBlock.IsNull())
        return {};
    if (!params.founding_adaptive && !params.founding_custody_only) {
        if (params.founding_genesis || !VerifyRegtestGenesisProof(header)) return {};
        return uint256{regtest::PROOF};
    }
    if (!params.founding_genesis || header.nVersion!=1 || !header.hashPrevBlock.IsNull() ||
        params.hashGenesisBlock!=uint256{mainnet_candidate::GENESIS_BLOCK_ID} ||
        header.nTime!=mainnet_candidate::GENESIS_TIME ||
        header.nBits!=mainnet_candidate::GENESIS_BITS ||
        header.nNonce!=mainnet_candidate::GENESIS_NONCE) return {};
    const auto& vector=*params.founding_genesis;
    if (vector.seed!=uint256{mainnet_candidate::SEED} ||
        vector.proof!=uint256{mainnet_candidate::GENESIS_PROOF} ||
        vector.merkle!=uint256{mainnet_candidate::GENESIS_MERKLE} ||
        header.hashMerkleRoot!=vector.merkle) return {};
    const auto expected=ConstructGenesis(header.nTime,header.nBits,header.nNonce);
    if (expected.GetHash()!=params.hashGenesisBlock || expected.hashMerkleRoot!=vector.merkle)
        return {};
    bool negative=false, overflow=false;
    arith_uint256 target;
    target.SetCompact(header.nBits,&negative,&overflow);
    if (negative || overflow || target==arith_uint256{} ||
        target>UintToArith256(params.powLimit) || target.GetCompact()!=header.nBits) return {};
    const auto digest=xnuva::pow::RandomXHeaderHashV2(header,vector.seed);
    if (digest!=vector.proof || UintToArith256(digest)>target) return {};
    return digest;
}
// Held factory input: verify the exact public candidate against the work
// limit, without constructing or enabling a production network.
inline std::optional<CBlock> VerifiedMainnetGenesisCandidate()
{
    auto block=ConstructGenesis(mainnet_candidate::GENESIS_TIME,mainnet_candidate::GENESIS_BITS,mainnet_candidate::GENESIS_NONCE);
    Consensus::Params params{};
    params.hashGenesisBlock=uint256{mainnet_candidate::GENESIS_BLOCK_ID};
    arith_uint256 limit;
    limit.SetCompact(mainnet_candidate::WORK_LIMIT_BITS);
    params.powLimit=ArithToUint256(limit);
    params.founding_adaptive.emplace();
    params.founding_genesis=Consensus::Params::FoundingGenesisVector{
        uint256{mainnet_candidate::SEED},uint256{mainnet_candidate::GENESIS_MERKLE},uint256{mainnet_candidate::GENESIS_PROOF}};
    if (!VerifyFoundingGenesisProof(block,params)) return {};
    return block;
}
} // namespace xnuva::founding
