// SPDX-License-Identifier: MIT
// Native constructor parity test against the independently solved regtest vector.
#include <kernel/founding_genesis_proof.h>
#include <consensus/merkle.h>
#include <script/script.h>
#include <iostream>
#include <stdexcept>
#include <vector>

int main()
{
    using namespace xnuva::founding;
    try {
        const auto block = ConstructGenesis(regtest::TIME, regtest::BITS, regtest::NONCE);
        if (block.vtx.size() != 1 || !block.vtx[0]->IsCoinBase() ||
            block.vtx[0]->vin.size() != 1 || block.vtx[0]->vout.size() != 1 ||
            block.vtx[0]->vout[0].nValue != 0 ||
            block.vtx[0]->vout[0].scriptPubKey != (CScript() << OP_RETURN) ||
            block.vtx[0]->vin[0].scriptSig != (CScript() << std::vector<unsigned char>(GENESIS_MESSAGE.begin(), GENESIS_MESSAGE.end())) ||
            BlockMerkleRoot(block) != block.hashMerkleRoot ||
            !VerifyRegtestGenesisProof(block)) {
            throw std::runtime_error("Native genesis mismatch");
        }
        // The native verifier must reject altered identity/target fields.
        CBlockHeader changed = block;
        ++changed.nNonce;
        if (VerifyRegtestGenesisProof(changed)) throw std::runtime_error("Changed nonce accepted");
        changed = block; ++changed.nTime;
        if (VerifyRegtestGenesisProof(changed)) throw std::runtime_error("Changed time accepted");
        changed = block; changed.nBits = 0x2100ffff;
        if (VerifyRegtestGenesisProof(changed)) throw std::runtime_error("Changed target accepted");
        changed = block; changed.hashMerkleRoot.SetNull();
        if (VerifyRegtestGenesisProof(changed)) throw std::runtime_error("Changed merkle accepted");
        changed = block; changed.hashPrevBlock = uint256{regtest::BLOCK_ID};
        if (VerifyRegtestGenesisProof(changed)) throw std::runtime_error("Changed predecessor accepted");
        std::cout << "PASS: native regtest genesis identity, RandomX proof and mutation rejection\n"
                  << "block_id=" << block.GetHash().GetHex() << "\n"
                  << "randomx_proof=" << regtest::PROOF << "\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "FAIL: " << e.what() << '\n';
        return 1;
    }
}
