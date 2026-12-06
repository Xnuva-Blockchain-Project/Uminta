// SPDX-License-Identifier: MIT
// Native zero-value genesis construction. Independent regtest vector pinned separately; mainnet identity not selected.
#pragma once
#include <consensus/merkle.h>
#include <primitives/block.h>
#include <primitives/transaction.h>
#include <script/script.h>
#include <cstdint>
#include <string_view>
#include <vector>

namespace xnuva::founding {
inline constexpr std::string_view GENESIS_MESSAGE = "E pluribus unum";

// No legacy public key, premine, or spendable genesis output. The caller
// supplies network-specific time, target and nonce; none are qualified here.
inline CBlock ConstructGenesis(std::uint32_t time, std::uint32_t bits, std::uint32_t nonce)
{
    CMutableTransaction tx;
    tx.version = 1;
    tx.vin.resize(1);
    tx.vout.resize(1);
    tx.vin[0].prevout.SetNull();
    tx.vin[0].scriptSig = CScript() << std::vector<unsigned char>(GENESIS_MESSAGE.begin(), GENESIS_MESSAGE.end());
    tx.vout[0].nValue = 0;
    tx.vout[0].scriptPubKey = CScript() << OP_RETURN;
    CBlock block;
    block.nVersion = 1;
    block.nTime = time;
    block.nBits = bits;
    block.nNonce = nonce;
    block.hashPrevBlock.SetNull();
    block.vtx.push_back(MakeTransactionRef(std::move(tx)));
    block.hashMerkleRoot = BlockMerkleRoot(block);
    return block;
}
} // namespace xnuva::founding
