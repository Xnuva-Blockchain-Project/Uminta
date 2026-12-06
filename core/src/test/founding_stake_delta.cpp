// SPDX-License-Identifier: MIT
// Isolated signed stake candidate using real native parent UTXO/cache and
// shared PoS digest. No production proof serialization or activation.
#include <consensus/founding_stake.h>
#include <consensus/merkle.h>
#include <arith_uint256.h>
#include <key.h>
#include <script/interpreter.h>
#include <util/translation.h>
#include <array>
#include <iostream>
#include <stdexcept>

const TranslateFn G_TRANSLATION_FUN{nullptr};
using namespace xnuva::founding;
static void Require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}
static xnuva::pos::Hash Bytes(const uint256& v) {
    xnuva::pos::Hash b{};
    std::copy(v.begin(), v.end(), b.begin());
    return b;
}
int main() {
    try {
        ECC_Context ecc;
        std::array<unsigned char, 32> secret{};
        secret.back() = 1; // public deterministic fixture; never use as a real key
        CKey key;
        key.Set(secret.begin(), secret.end(), true);
        const auto pub = key.GetPubKey();
        const CScript stake_script = CScript() << std::vector<unsigned char>(pub.begin(), pub.end()) << OP_CHECKSIG;
        const CScript developer = CScript() << OP_2;
        constexpr int HEIGHT = 513;
        std::array<CBlockIndex, HEIGHT> history{};
        std::array<uint256, HEIGHT> ids{};
        for (int h = 0; h < HEIGHT; ++h) {
            CBlockHeader header;
            header.nVersion = 1;
            header.nNonce = h;
            header.nTime = 1000 + h * 16;
            header.nBits = 0x1d00ffff;
            if (h) header.hashPrevBlock = ids[h-1];
            ids[h] = header.GetHash();
            history[h].phashBlock = &ids[h];
            history[h].nHeight = h;
            history[h].nTime = header.nTime;
            history[h].pprev = h ? &history[h-1] : nullptr;
            history[h].BuildSkip();
        }
        const auto& parent = history.back();
        CCoinsView base;
        CCoinsViewCache view(&base);
        view.SetBestBlock(parent.GetBlockHash());
        const COutPoint outpoint{Txid::FromUint256(uint256{9}),0};
        Coin coin{CTxOut{2*COIN, stake_script},1,false};
        coin.stake_eligible = COIN;
        view.AddCoin(outpoint, Coin{coin}, false);
        const IssuanceRecord ledger{ids.back(), ids[HEIGHT-2], HEIGHT-1, {2*COIN,0,2'000'000,0,0}};
        arith_uint256 limit;
        limit.SetCompact(0x1d00ffff);
        const StakePolicy policy{{{40'000'000*COIN,50'000'000*COIN,10'000'000*COIN},developer},
            ArithToUint256(limit),15};
        const uint256 modifier = NextStakeModifier(ids.back(), ids[0]);
        CBlock block;
        block.nVersion = 1;
        block.hashPrevBlock = ids.back();
        block.nBits = 0x1d00ffff;
        block.nTime = (parent.nTime + 16) & ~uint32_t{15};
        bool found{false};
        xnuva::pos::Kernel kernel{Bytes(modifier),history[1].nTime,Bytes(outpoint.hash.ToUint256()),outpoint.n,block.nTime};
        // Bounded, deterministic fixture search. No actual network mining.
        for (int n = 0; n < 4096; ++n, block.nTime += 16) {
            kernel.time = block.nTime;
            if (StakeKernelMeetsTarget(kernel,block.nBits,policy.target_limit,coin.stake_eligible)) { found=true; break; }
        }
        Require(found,"find deterministic kernel fixture");
        Require(!StakeKernelMeetsTarget(kernel,block.nBits,policy.target_limit,COIN-1),"minimum stake");
        arith_uint256 huge;
        huge.SetCompact(0x207fffff);
        Require(!StakeKernelMeetsTarget(kernel,0x207fffff,ArithToUint256(huge),COIN),"reject weighted overflow");
        CMutableTransaction cb;
        cb.vin.resize(1);
        cb.vin[0].prevout.SetNull();
        cb.vin[0].scriptSig = CScript() << HEIGHT << OP_0;
        cb.vout.emplace_back(0,CScript() << OP_RETURN);
        block.vtx.push_back(MakeTransactionRef(std::move(cb)));
        CMutableTransaction stake;
        stake.vin.resize(1);
        stake.vin[0].prevout = outpoint;
        stake.vout.emplace_back(0,StakeMarker(block,HEIGHT));
        stake.vout.push_back(coin.out);
        stake.vout.emplace_back(99,stake_script);
        stake.vout.emplace_back(1,developer);
        std::vector<unsigned char> signature;
        Require(key.Sign(SignatureHash(stake_script,stake,0,SIGHASH_ALL,coin.out.nValue,SigVersion::BASE),signature),"sign coinstake");
        signature.push_back(SIGHASH_ALL);
        stake.vin[0].scriptSig = CScript() << signature;
        block.vtx.push_back(MakeTransactionRef(stake));
        block.hashMerkleRoot = BlockMerkleRoot(block);
        std::vector<unsigned char> block_sig;
        Require(key.Sign(block.GetHash(),block_sig),"sign block");
        CBlockUndo undo;
        undo.vtxundo.emplace_back();
        undo.vtxundo[0].vprevout.push_back(coin);
        const auto check = [&] (const CCoinsViewCache& coins,const CBlock& b,const CBlockUndo& u,
                                uint32_t bits,const std::vector<unsigned char>& sig) {
            return CheckStakeCandidate(policy,parent,coins,ledger,b,u,modifier,bits,sig);
        };
        const auto result = check(view,block,undo,block.nBits,block_sig);
        Require(result && result->record.issued.staking == 99 &&
            result->record.issued.mining == ledger.issued.mining &&
            result->record.issued.development == ledger.issued.development+1 &&
            result->eligible == std::vector<CAmount>{0,COIN,99,0},"signed stake and principal accounting");
        Require(!check(view,block,undo,0x1c00ffff,block_sig),"wrong contextual target");
        auto wrong_sig=block_sig;
        wrong_sig.back() ^= 1;
        Require(!check(view,block,undo,block.nBits,wrong_sig),"invalid block signature");
        Require(!check(view,block,{},block.nBits,block_sig),"missing undo");
        CCoinsViewCache immature(&base);
        immature.SetBestBlock(ids.back());
        Coin young=coin;
        young.nHeight=2;
        immature.AddCoin(outpoint,Coin{young},false);
        auto young_undo=undo;
        young_undo.vtxundo[0].vprevout[0]=young;
        Require(!check(immature,block,young_undo,block.nBits,block_sig),"511 blocks immature");
        CCoinsViewCache ineligible(&base);
        ineligible.SetBestBlock(ids.back());
        Coin low=coin;
        low.stake_eligible=COIN-1;
        ineligible.AddCoin(outpoint,Coin{low},false);
        auto low_undo=undo;
        low_undo.vtxundo[0].vprevout[0]=low;
        Require(!check(ineligible,block,low_undo,block.nBits,block_sig),"ineligible value");
        Require(view.SpendCoin(outpoint),"remove kernel");
        Require(!check(view,block,undo,block.nBits,block_sig),"spent kernel");
        std::cout << "PASS: pinned PoS kernel, checked target weighting, signed native parent stake, maturity and selective reward accounting\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "FAIL: " << e.what() << '\n';
        return 1;
    }
}
