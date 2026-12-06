// SPDX-License-Identifier: MIT
// U05c.1 delta: connect, disconnect and replay real signed stake and actual
// RandomX work through native UTXO caches; synthetic historical prefix.
// Not network admission, daemon startup, or validation of the prefix.
#include <consensus/founding_hybrid.h>
#include <consensus/founding_hybrid_coins.h>
#include <streams.h>
#include <consensus/merkle.h>
#include <consensus/pow/pow_contextual_hash.h>
#include <key.h>
#include <pow.h>
#include <script/interpreter.h>
#include <txdb.h>
#include <util/fs.h>
#include <util/translation.h>
#include <array>
#include <iostream>
#include <stdexcept>

const TranslateFn G_TRANSLATION_FUN{nullptr};
using namespace xnuva::founding;
static void Require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}
static xnuva::pos::Hash Bytes(const uint256& value) {
    xnuva::pos::Hash result{};
    std::copy(value.begin(), value.end(), result.begin());
    return result;
}
static CTransactionRef Coinbase(int height, CAmount pub, const CScript& script,
    CAmount dev, const CScript& developer)
{
    CMutableTransaction tx;
    tx.vin.resize(1);
    tx.vin[0].prevout.SetNull();
    tx.vin[0].scriptSig = CScript() << height << OP_0;
    tx.vout.emplace_back(pub, script);
    if (dev) tx.vout.emplace_back(dev, developer);
    return MakeTransactionRef(std::move(tx));
}
int main(int argc, char** argv) {
    try {
        Require(argc == 2, "supply a fresh isolated database path");
        const auto path = fs::PathFromString(argv[1]);
        Require(!fs::exists(path), "refuse an existing database");
        const DBParams dbparams{.path=path, .cache_bytes=1U<<20,
            .memory_only=false, .wipe_data=false, .obfuscate=true};
        ECC_Context ecc;
        LOCK(cs_main);
        std::array<unsigned char,32> secret{};
        secret.back() = 1; // public deterministic test key, never a wallet key
        CKey key;
        key.Set(secret.begin(), secret.end(), true);
        const auto pubkey = key.GetPubKey();
        const CScript script = CScript() << std::vector<unsigned char>(pubkey.begin(),pubkey.end()) << OP_CHECKSIG;
        const CScript developer = CScript() << OP_2;
        arith_uint256 work_limit, stake_limit;
        work_limit.SetCompact(0x207fffff);
        stake_limit.SetCompact(0x1d00ffff);
        const HybridPolicy policy{{{40'000'000*COIN,50'000'000*COIN,10'000'000*COIN},developer},
            ArithToUint256(work_limit), ArithToUint256(stake_limit)};
        Consensus::Params params{};
        params.powLimit = policy.work_limit;
        params.randomx_activation_height = 1;
        params.randomx_seed_epoch_length = RANDOMX_SEED_EPOCH_BLOCKS;
        constexpr int HEIGHT = 513;
        std::array<CBlockIndex,HEIGHT+1> index{};
        std::array<uint256,HEIGHT+1> ids{};
        IssuanceRecord work_record, stake_record;
        COutPoint reward_out;
        {
            CCoinsViewDB db(dbparams,{});
            CCoinsViewCache view(&db);
            IssuanceRecord parent_record;
            // Explicit synthetic history: validates transitions/storage, not
            // 512 RandomX hashes. Actual new work proof checked below.
            for (int h=0; h<HEIGHT; ++h) {
                CBlockHeader header;
                header.nVersion=1;
                header.nTime=1000+h*180;
                header.nNonce=h;
                header.nBits=0x207fffff;
                if (h) {
                    header.hashPrevBlock=ids[h-1];
                    const auto bits=NextHybridBits(policy,parent_record,HybridProof::Work);
                    Require(bits && *bits==0x207fffff,"bootstrap work spacing");
                    header.nBits=*bits;
                }
                ids[h]=header.GetHash();
                index[h].phashBlock=&ids[h];
                index[h].nHeight=h;
                index[h].nVersion=header.nVersion;
                index[h].nTime=header.nTime;
                index[h].nBits=header.nBits;
                index[h].nStatus=BLOCK_VALID_SCRIPTS;
                index[h].pprev=h?&index[h-1]:nullptr;
                index[h].BuildSkip();
                IssuanceRecord next{ids[h],h?ids[h-1]:uint256{},h,{}};
                if (!h) next.hybrid=GenesisProofHistory(ids[h]);
                else {
                    const auto meta=DeriveVerifiedHistory(policy,parent_record,header,{});
                    Require(meta.has_value(),"fixture work history");
                    next.hybrid=*meta;
                }
                if (h==HEIGHT-1) next.issued={2*COIN,0,2'000'000,0,0};
                Require(view.StageIssuance(next),"persist branch proof metadata");
                view.SetBestBlock(next.block);
                parent_record=next;
            }
            const auto& parent=index[HEIGHT-1];
            Require(parent_record.hybrid.work.count==512 &&
                parent_record.hybrid.stake.count==0,"work-only bootstrap");
            const COutPoint kernel_out{Txid::FromUint256(uint256{9}),0};
            Coin coin{CTxOut{2*COIN,script},1,false};
            coin.stake_eligible=COIN;
            view.AddCoin(kernel_out,Coin{coin},false);
            const COutPoint fee_input{Txid::FromUint256(uint256{10}),0};
            Coin fee_coin{CTxOut{1000,CScript()<<OP_TRUE},1,false};
            fee_coin.stake_eligible=700;
            view.AddCoin(fee_input,Coin{fee_coin},false);
            CBlock stake;
            stake.nVersion=static_cast<int32_t>(1|STAKE_VERSION_BIT);
            stake.hashPrevBlock=parent_record.block;
            stake.nBits=*NextHybridBits(policy,parent_record,HybridProof::Stake);
            stake.nTime=(parent.nTime+16)&~uint32_t{15};
            bool found=false;
            xnuva::pos::Kernel kernel{Bytes(parent_record.hybrid.modifier),index[1].nTime,
                Bytes(kernel_out.hash.ToUint256()),kernel_out.n,stake.nTime};
            for (int n=0;n<4096;++n,stake.nTime+=16) {
                kernel.time=stake.nTime;
                if (StakeKernelMeetsTarget(kernel,stake.nBits,policy.stake_limit,coin.stake_eligible)) {found=true;break;}
            }
            Require(found,"signed stake fixture kernel");
            stake.vtx.push_back(Coinbase(HEIGHT,0,CScript()<<OP_RETURN,0,developer));
            CMutableTransaction tx;
            tx.vin.resize(1);
            tx.vin[0].prevout=kernel_out;
            tx.vout.emplace_back(0,StakeMarker(stake,HEIGHT));
            tx.vout.push_back(coin.out);
            tx.vout.emplace_back(99,script);
            tx.vout.emplace_back(1,developer);
            std::vector<unsigned char> sig;
            Require(key.Sign(SignatureHash(script,tx,0,SIGHASH_ALL,coin.out.nValue,SigVersion::BASE),sig),"sign coinstake");
            sig.push_back(SIGHASH_ALL);
            tx.vin[0].scriptSig=CScript()<<sig;
            stake.vtx.push_back(MakeTransactionRef(tx));
            stake.hashMerkleRoot=BlockMerkleRoot(stake);
            std::vector<unsigned char> block_sig;
            Require(key.Sign(stake.GetHash(),block_sig),"sign stake header");
            CBlockUndo undo;
            undo.vtxundo.emplace_back();
            undo.vtxundo[0].vprevout.push_back(coin);
            const auto accepted=CheckHybridCandidate(policy,params,parent,view,stake,undo,block_sig);
            Require(accepted && accepted->proof==HybridProof::Stake &&
                accepted->reward_tx_index==1 && accepted->record.issued.staking==99 &&
                accepted->record.hybrid.work==parent_record.hybrid.work &&
                accepted->record.hybrid.proven_work==parent_record.hybrid.proven_work &&
                accepted->record.hybrid.stake.count==1 &&
                accepted->eligibility==std::vector<CAmount>{0,COIN,99,0},"authenticated hybrid stake");
            Require(!CheckHybridCandidate(policy,params,parent,view,stake,undo,{}),"reject unsigned stake header");
            auto wrong=block_sig;
            wrong.back()^=1;
            Require(!CheckHybridCandidate(policy,params,parent,view,stake,undo,wrong),"reject invalid signature");
            Require(!AccountWorkBlock(policy.reward,parent_record,stake,HEIGHT,undo),"no stake as work reward");
            stake_record=accepted->record;
            Require(CompareHybridCandidates(stake_record,parent_record)==1,"stake extension of same work anchor");
            auto fraudulent=stake_record;
            fraudulent.hybrid.proven_work=uint256{1};
            Require(!fraudulent.StorageFollows(parent_record),"reject fabricated stake work");
            constexpr auto flags=SCRIPT_VERIFY_P2SH | SCRIPT_VERIFY_DERSIG |
                SCRIPT_VERIFY_CHECKLOCKTIMEVERIFY | SCRIPT_VERIFY_CHECKSEQUENCEVERIFY |
                SCRIPT_VERIFY_WITNESS | SCRIPT_VERIFY_NULLDUMMY;
            // The new native transition constructs undo from the parent UTXOs,
            // rather than manually fabricating or applying reward coins.
            Require(!ConnectHybridCoins(policy,params,index[HEIGHT-1],view,stake,wrong,flags) &&
                view.GetBestBlock()==parent_record.block && view.GetCoin(kernel_out)->stake_eligible==COIN,
                "failed proof leaves parent UTXOs and tip unchanged");
            const auto connected_stake=ConnectHybridCoins(policy,params,index[HEIGHT-1],view,stake,block_sig,flags);
            Require(connected_stake && connected_stake->vtxundo.size()==1 &&
                connected_stake->vtxundo[0].vprevout[0].stake_eligible==COIN &&
                view.GetBestBlock()==stake_record.block && !view.GetCoin(kernel_out) &&
                view.GetIssuanceAt(stake_record.block)==stake_record,"connect stake with actual undo");
            const COutPoint principal{stake.vtx[1]->GetHash(),1};
            const COutPoint stake_reward{stake.vtx[1]->GetHash(),2};
            Require(view.GetCoin(principal)->stake_eligible==COIN &&
                view.GetCoin(stake_reward)->stake_eligible==99 &&
                view.GetCoin(COutPoint(stake.vtx[1]->GetHash(),3))->stake_eligible==0,
                "principal, subsidy and developer provenance");
            DataStream stake_undo_bytes;
            stake_undo_bytes << *connected_stake;
            CBlockUndo restored_stake;
            stake_undo_bytes >> restored_stake;
            auto damaged=restored_stake;
            damaged.vtxundo[0].vprevout[0].stake_eligible=0;
            Require(!DisconnectHybridCoins(policy,params,index[HEIGHT-1],view,stake,damaged,block_sig) &&
                view.GetBestBlock()==stake_record.block && view.GetCoin(principal).has_value(),
                "reject altered undo without changing state");
            Require(DisconnectHybridCoins(policy,params,index[HEIGHT-1],view,stake,restored_stake,block_sig) &&
                view.GetBestBlock()==parent_record.block && view.GetCoin(kernel_out)->stake_eligible==COIN &&
                !view.GetCoin(principal) && !view.GetCoin(stake_reward),"strict stake disconnect");
            Require(ReplayHybridCoins(policy,params,index[HEIGHT-1],view,stake,restored_stake,block_sig) &&
                ReplayHybridCoins(policy,params,index[HEIGHT-1],view,stake,restored_stake,block_sig) &&
                view.GetBestBlock()==stake_record.block && !view.GetCoin(kernel_out) &&
                view.GetCoin(principal)->stake_eligible==COIN &&
                view.GetCoin(stake_reward)->stake_eligible==99,"idempotent stake replay");
            ids[HEIGHT]=stake_record.block;
            auto& stake_index=index[HEIGHT];
            stake_index.phashBlock=&ids[HEIGHT];
            stake_index.nHeight=HEIGHT;
            stake_index.nVersion=stake.nVersion;
            stake_index.nTime=stake.nTime;
            stake_index.nBits=stake.nBits;
            stake_index.nStatus=BLOCK_VALID_SCRIPTS;
            stake_index.pprev=&index[HEIGHT-1];
            stake_index.BuildSkip();
            const auto next_work=NextHybridBits(policy,stake_record,HybridProof::Work);
            Require(next_work && *next_work!=0x207fffff && *next_work!=stake.nBits,
                "separate adaptive work target after first stake");
            Require(NextHybridBits(policy,stake_record,HybridProof::Stake)==stake.nBits,
                "independent stake target");
            CBlock work;
            work.nVersion=1;
            work.hashPrevBlock=stake_record.block;
            work.nBits=*next_work;
            work.nTime=stake.nTime+180;
            work.vtx.push_back(Coinbase(HEIGHT+1,497,script,3,developer));
            CMutableTransaction payment;
            payment.vin.resize(1);
            payment.vin[0].prevout=fee_input;
            payment.vout.emplace_back(600,CScript()<<OP_TRUE);
            work.vtx.push_back(MakeTransactionRef(payment));
            CBlockUndo expected_work_undo;
            expected_work_undo.vtxundo.emplace_back();
            expected_work_undo.vtxundo[0].vprevout.push_back(fee_coin);
            work.hashMerkleRoot=BlockMerkleRoot(work);
            bool solved=false;
            for (int attempt=0;attempt<64;++attempt,++work.nNonce) {
                const auto digest=xnuva::consensus_pow::CalculateContextualPoWHash(work,&stake_index,params);
                if (digest && CheckProofOfWorkImpl(*digest,work.nBits,params)) {solved=true;break;}
            }
            Require(solved,"real contextual RandomX work proof");
            const auto verified=CheckHybridCandidate(policy,params,stake_index,view,work,expected_work_undo,{});
            Require(verified && verified->proof==HybridProof::Work &&
                verified->record.hybrid.stake==stake_record.hybrid.stake &&
                verified->record.hybrid.work.count==513 &&
                verified->record.issued.mining==stake_record.issued.mining+99,
                "authenticated work after stake");
            CBlock invalid=work;
            bool rejected_digest=false;
            for (int attempt=0;attempt<64;++attempt) {
                ++invalid.nNonce;
                const auto digest=xnuva::consensus_pow::CalculateContextualPoWHash(invalid,&stake_index,params);
                if (digest && !CheckProofOfWorkImpl(*digest,invalid.nBits,params)) {rejected_digest=true;break;}
            }
            Require(rejected_digest && !CheckHybridCandidate(policy,params,stake_index,view,invalid,expected_work_undo,{}),
                "reject actual invalid RandomX digest");
            CBlock relabelled=work;
            relabelled.nVersion|=static_cast<int32_t>(STAKE_VERSION_BIT);
            Require(!CheckHybridCandidate(policy,params,stake_index,view,relabelled,{},{}),
                "no work-to-stake relabelling");
            work_record=verified->record;
            Require(CompareHybridCandidates(work_record,stake_record)==1,"proven work preference");
            auto forged=work_record;
            forged.hybrid.proven_work=stake_record.hybrid.proven_work;
            Require(!forged.StorageFollows(stake_record),"reject incorrect work credit");
            Require(!ConnectHybridCoins(policy,params,stake_index,view,invalid,{},flags) &&
                view.GetBestBlock()==stake_record.block,"invalid RandomX leaves tip unchanged");
            const auto work_undo=ConnectHybridCoins(policy,params,stake_index,view,work,{},flags);
            Require(work_undo && work_undo->vtxundo.size()==1 &&
                work_undo->vtxundo[0].vprevout[0].stake_eligible==700 &&
                view.GetBestBlock()==work_record.block &&
                view.GetIssuanceAt(work_record.block)==work_record && !view.GetCoin(fee_input) &&
                view.GetCoin(COutPoint(work.vtx[1]->GetHash(),0))->stake_eligible==600,
                "connect actual RandomX work and ordinary fee transfer");
            reward_out=COutPoint{work.vtx[0]->GetHash(),0};
            Require(DisconnectHybridCoins(policy,params,stake_index,view,work,*work_undo,{}) &&
                view.GetBestBlock()==stake_record.block && !view.GetCoin(reward_out) &&
                view.GetCoin(fee_input)->stake_eligible==700,"strict work disconnect");
            Require(ReplayHybridCoins(policy,params,stake_index,view,work,*work_undo,{}) &&
                view.GetCoin(reward_out)->stake_eligible==197 && !view.GetCoin(fee_input),"work replay");
            view.Flush();
        }
        {
            CCoinsViewDB db(dbparams,{});
            Require(db.GetBestBlock()==work_record.block &&
                db.GetIssuanceAt(work_record.block)==work_record &&
                db.GetIssuanceAt(stake_record.block)==stake_record,"reopen authenticated hybrid metadata");
            const auto coin=db.GetCoin(reward_out);
            Require(coin && coin->stake_eligible==197,"reopen work reward provenance");
            Require(CompareHybridCandidates(*db.GetIssuanceAt(work_record.block),
                *db.GetIssuanceAt(stake_record.block))==1,"persistent work-only score");
        }
        std::cout<<"PASS: native hybrid coin connection, exact serialized undo, strict rollback, idempotent replay, signed stake and RandomX work\n";
        return 0;
    } catch(const std::exception& e) {
        std::cerr<<"FAIL: "<<e.what()<<'\n';
        return 1;
    }
}
