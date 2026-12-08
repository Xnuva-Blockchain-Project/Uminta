// SPDX-License-Identifier: MIT
// U05c.1 delta: connect, disconnect and replay real signed stake and actual
// RandomX work through native UTXO caches; synthetic historical prefix.
// Not network admission, daemon startup, or validation of the prefix.
#include <consensus/founding_hybrid.h>
#include <kernel/founding_genesis_proof.h>
#include <consensus/founding_hybrid_coins.h>
#include <consensus/founding_producer.h>
#include <kernel/coinstats.h>
#include <crypto/muhash.h>
#ifdef UMINTA_TEST_PROTECTED
#include <wallet_keys.hpp>
#include <openssl/rand.h>
#include <openssl/crypto.h>
#endif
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
#include <limits>
#include <stdexcept>
#include <string_view>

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
// Focused arithmetic/history regression only. No mining, database or key work.
static void CheckIssuanceBoundedStake()
{
    // Exercise the changed comparator without repeating the chain campaign.
    const arith_uint256 score{1};
    const uint256 low{1},high{2};
    Require(CompareFoundingOrder(score,low,1000,high,score,high,1,low)==-1 &&
        CompareFoundingOrder(score,high,1,low,score,low,1000,high)==1,
        "symmetric native anchor ordering before suffix length");
    Require(CompareFoundingOrder(score,low,1000,high,score,low,999,low)==1 &&
        CompareFoundingOrder(score,low,1000,high,score,low,1000,low)==1 &&
        CompareFoundingOrder(score,low,1000,low,score,low,1000,high)==-1 &&
        CompareFoundingOrder(score,low,1000,low,score,low,1000,low)==0,
        "native same-anchor height and tip ordering");
    Require(CompareFoundingOrder(score+arith_uint256{1},low,1,low,score,high,1000,high)==1,
        "work preference unchanged");
    arith_uint256 work,stake;
    work.SetCompact(0x1e7f328b);
    stake.SetCompact(0x1d00ffff);
    HybridPolicy policy{{PRODUCTION_ISSUANCE_LIMITS,CScript()<<OP_TRUE},
        ArithToUint256(work),ArithToUint256(stake),15,16,false,true,0x1e7f328b,0x1d00ffff};
    IssuanceRecord genesis{uint256{1},uint256{},0,{}};
    genesis.hybrid=GenesisProofHistory(genesis.block);
    Require(NextHybridBits(policy,genesis,HybridProof::Stake)==0x1d00ffff,
        "zero issuance uses minimum weight guard");
    IssuanceRecord parent{uint256{2},uint256{1},512,{500*COIN,0,0,0,0}};
    parent.hybrid.proof=static_cast<uint8_t>(HybridProof::Work);
    parent.hybrid.work={512,parent.block,100000,99820,0x1e7f328b};
    parent.hybrid.proven_work=uint256{3};
    Require(parent.WellFormed() && ValidIssued(parent.issued,policy.reward.limits,parent.height),
        "bounded target fixture parent");
    const auto bounded=NextHybridBits(policy,parent,HybridProof::Stake);
    Require(bounded && *bounded!=0x1d00ffff,"first stake is supply bounded");
    arith_uint256 decoded;
    decoded.SetCompact(*bounded);
    Require(decoded<=~arith_uint256{0}/arith_uint256{500*COIN},
        "no eligible principal can overflow at bounded target");
    const auto work_before=NextHybridBits(policy,parent,HybridProof::Work);
    policy.issuance_bounded_stake=false;
    Require(NextHybridBits(policy,parent,HybridProof::Stake)==0x1d00ffff &&
        NextHybridBits(policy,parent,HybridProof::Work)==work_before,
        "fixture stake and work lane unchanged");
    policy.issuance_bounded_stake=true;
    parent.hybrid.work.count=511;
    parent.hybrid.stake={1,uint256{4},99000,0,0x1d00ffff};
    Require(NextHybridBits(policy,parent,HybridProof::Stake)==bounded,
        "one-sample historical target also clamped");
    parent.issued.mining=MAX_LIFETIME_ATOMS;
    Require(!NextHybridBits(policy,parent,HybridProof::Stake),
        "reject issuance beyond branch allowance");
    arith_uint256 easier;
    easier.SetCompact(0x1f03a411);
    policy.work_limit=ArithToUint256(easier);
    Require(NextHybridBits(policy,genesis,HybridProof::Work)==0x1e7f328b,
        "first work target independent of easiest limit");
    CBlockIndex genesis_index;
    genesis_index.nHeight=0;
    Require(NextHeaderWorkBits(policy,genesis_index)==0x1e7f328b,
        "header and issuance first work target agree");
    policy.initial_work_bits=0x207fffff;
    Require(!policy.Valid(),"reject initial work target above limit");
    policy.initial_work_bits=0;
    Require(!policy.Valid(),"reject missing adaptive initial target");
    std::cout<<"PASS: production issuance-bounded stake target arithmetic and history\n";
}

int main(int argc, char** argv) {
    try {
        if (argc==2 && std::string_view{argv[1]}=="--pinned-mainnet-genesis-only") {
            Require(VerifiedMainnetGenesisCandidate().has_value(),"pinned mainnet candidate verification");
            std::cout<<"PASS: exact held mainnet genesis candidate\n";
            return 0;
        }
        if (argc==2 && std::string_view{argv[1]}=="--issuance-bounded-stake-only") {
            CheckIssuanceBoundedStake();
            return 0;
        }
        Require(argc==2 || (argc==3 && std::string_view{argv[2]}=="--protected-stake-only"),
            "supply a fresh isolated database path [--protected-stake-only]");
        const bool protected_only=argc==3;
#ifndef UMINTA_TEST_PROTECTED
        Require(!protected_only,"protected stake delta requires wallet and Quantum Shield");
#endif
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
        CAmount expected_work_eligible=0;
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
            CScript fee_script=CScript()<<OP_TRUE;
#ifdef UMINTA_TEST_PROTECTED
            // Reuse the existing Profundus wallet module's actual key generation
            // and dual-signature transaction transcript, not a mock verifier.
            struct FixtureSecret { std::array<uint8_t,32> bytes{}; ~FixtureSecret(){OPENSSL_cleanse(bytes.data(),bytes.size());} } wrapping;
            Require(RAND_priv_bytes(wrapping.bytes.data(),32)==1,"generate isolated wrapping key");
            params.hashGenesisBlock=ids[0];
            const auto chain=Bytes(params.hashGenesisBlock);
            const auto protected_key=profundus::wallet::generate(chain,wrapping.bytes);
            Require(protected_key.has_value(),"generate hybrid wallet fixture");
            const auto commitment=protected_key->public_pair.commitment;
            fee_script=CScript()<<OP_2<<std::vector<unsigned char>(commitment.begin(),commitment.end());
            if (protected_only) {
                // Synthetic authenticated parent prefix is reused; no new
                // RandomX bootstrap or repetition of the earlier full delta.
                namespace ptx=profundus::tx;
                CCoinsViewCache protected_view(&view);
                Require(coin.nHeight<=static_cast<unsigned int>(std::numeric_limits<int>::max()),"fixture coin height range");
                Coin protected_coin{CTxOut{coin.out.nValue,fee_script},static_cast<int>(coin.nHeight),false};
                protected_coin.stake_eligible=coin.stake_eligible;
                Require(protected_view.SpendCoin(kernel_out),"replace fixture principal in disposable view");
                protected_view.AddCoin(kernel_out,Coin{protected_coin},false);
                CBlock candidate;
                candidate.nVersion=static_cast<int32_t>(1|STAKE_VERSION_BIT);
                candidate.hashPrevBlock=parent_record.block;
                candidate.nBits=*NextHybridBits(policy,parent_record,HybridProof::Stake);
                candidate.nTime=(parent.nTime+16)&~uint32_t{15};
                xnuva::pos::Kernel k{Bytes(parent_record.hybrid.modifier),index[1].nTime,
                    Bytes(kernel_out.hash.ToUint256()),kernel_out.n,candidate.nTime};
                bool solved=false;
                for (int n=0;n<4096;++n,candidate.nTime+=16) {
                    k.time=candidate.nTime;
                    if (StakeKernelMeetsTarget(k,candidate.nBits,policy.stake_limit,protected_coin.stake_eligible)) {
                        solved=true;break;
                    }
                }
                Require(solved,"protected stake fixture kernel");
                const auto built=BuildStakeReward(policy.reward,parent_record,candidate,HEIGHT,0,
                    kernel_out,protected_coin,fee_script);
                Require(built.has_value(),"protected stake reward template");
                CMutableTransaction signed_tx=*built;
                const std::array<ptx::Prevout,1> inputs{{{Bytes(kernel_out.hash.ToUint256()),
                    kernel_out.n,static_cast<uint64_t>(protected_coin.out.nValue),
                    {fee_script.data(),fee_script.size()},signed_tx.vin[0].nSequence}}};
                std::vector<ptx::Output> outputs;
                for (const auto& out:signed_tx.vout)
                    outputs.push_back({static_cast<uint64_t>(out.nValue),
                        {out.scriptPubKey.data(),out.scriptPubKey.size()}});
                ptx::Digest digest{},bound{};
                Require(ptx::transaction_commitment(chain,signed_tx.version,inputs,outputs,
                    signed_tx.nLockTime,digest)==ptx::Result::ok &&
                    ptx::spending_commitment(digest,0,1,bound)==ptx::Result::ok,
                    "protected coinstake signing commitment");
                const auto authorization=profundus::wallet::sign_candidate(chain,commitment,bound,
                    wrapping.bytes,protected_key->encrypted);
                Require(authorization.has_value(),"dual-sign coinstake");
                const auto fields=ptx::parse_witness(*authorization);
                Require(fields.has_value(),"parse coinstake witness");
                for (const auto field:{fields->classical_key,fields->pq_key,
                    fields->classical_signature,fields->pq_signature})
                    signed_tx.vin[0].scriptWitness.stack.emplace_back(field.begin(),field.end());
                const auto seal=[&](const CMutableTransaction& transaction) {
                    CBlock result(static_cast<const CBlockHeader&>(candidate));
                    result.vtx.push_back(Coinbase(HEIGHT,0,CScript()<<OP_RETURN,0,developer));
                    result.vtx.push_back(MakeTransactionRef(transaction));
                    Require(PrepareFoundingWitness(result),"protected stake witness commitment");
                    result.hashMerkleRoot=BlockMerkleRoot(result);
                    const auto signature=profundus::wallet::sign_candidate(chain,commitment,
                        Bytes(ProtectedStakeHeaderDigest(params.hashGenesisBlock,result)),
                        wrapping.bytes,protected_key->encrypted);
                    Require(signature.has_value(),"dual-sign protected header");
                    result.stake_signature.assign(signature->begin(),signature->end());
                    return result;
                };
                const auto block=seal(signed_tx);
                Require(block.stake_signature.size()==PROTECTED_STAKE_WITNESS_BYTES &&
                    CheckStoredStakeSignature(block,params.hashGenesisBlock) &&
                    !CheckStoredStakeSignature(block,uint256{1}),"protected header and chain domain");
                DataStream bytes;
                bytes<<TX_WITH_WITNESS(block);
                CBlock decoded;
                bytes>>TX_WITH_WITNESS(decoded);
                Require(bytes.empty() && decoded.GetHash()==block.GetHash() &&
                    decoded.stake_signature==block.stake_signature &&
                    CheckStoredStakeSignature(decoded,params.hashGenesisBlock),"protected stake wire roundtrip");
                constexpr auto flags=SCRIPT_VERIFY_P2SH | SCRIPT_VERIFY_DERSIG |
                    SCRIPT_VERIFY_CHECKLOCKTIMEVERIFY | SCRIPT_VERIFY_CHECKSEQUENCEVERIFY |
                    SCRIPT_VERIFY_WITNESS | SCRIPT_VERIFY_NULLDUMMY;
                auto invalid=block;
                invalid.stake_signature.back()^=1;
                Require(!CheckStoredStakeSignature(invalid,params.hashGenesisBlock) &&
                    !ConnectHybridCoins(policy,params,index[HEIGHT-1],protected_view,invalid,
                        StoredStakeSignature(invalid),flags),"reject altered protected header signature");
                auto bad_tx=signed_tx;
                bad_tx.vin[0].scriptWitness.stack[3].back()^=1;
                const auto bad=seal(bad_tx);
                Require(CheckStoredStakeSignature(bad,params.hashGenesisBlock) &&
                    !ConnectHybridCoins(policy,params,index[HEIGHT-1],protected_view,bad,
                        StoredStakeSignature(bad),flags) &&
                    protected_view.GetBestBlock()==parent_record.block,
                    "valid header cannot override invalid protected coinstake");
                const auto undo=ConnectHybridCoins(policy,params,index[HEIGHT-1],protected_view,decoded,
                    StoredStakeSignature(decoded),flags);
                Require(undo.has_value(),"connect protected stake");
                const auto record=protected_view.GetIssuanceAt(decoded.GetHash());
                Require(record && record->hybrid.proven_work==parent_record.hybrid.proven_work &&
                    protected_view.GetCoin(COutPoint(decoded.vtx[1]->GetHash(),1))->out==protected_coin.out &&
                    protected_view.GetCoin(COutPoint(decoded.vtx[1]->GetHash(),1))->stake_eligible==protected_coin.stake_eligible,
                    "protected stake preserves principal and zero work credit");
                Require(DisconnectHybridCoins(policy,params,index[HEIGHT-1],protected_view,decoded,
                    *undo,StoredStakeSignature(decoded)) &&
                    ReplayHybridCoins(policy,params,index[HEIGHT-1],protected_view,decoded,
                    *undo,StoredStakeSignature(decoded)),"protected stake undo and authenticated replay");
                std::cout<<"PASS: protected stake dual authorization, chain domain, framing, mutation rejection, principal and replay\\n";
                return 0;
            }
#endif
            Coin fee_coin{CTxOut{1000,fee_script},1,false};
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
            const auto stake_plan=PlanReward(policy.reward.limits,parent_record.issued,HEIGHT,ProofKind::Stake,0);
            Require(stake_plan && stake_plan->gross>0,"stake reward plan");
            const auto built_stake=BuildStakeReward(policy.reward,parent_record,stake,HEIGHT,0,kernel_out,coin,script);
            Require(built_stake.has_value(),"construct native stake template");
            CMutableTransaction tx=*built_stake;
            const CAmount stake_eligible=stake_plan->accounted.public_subsidy;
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
                accepted->reward_tx_index==1 && accepted->record.issued.staking==stake_eligible &&
                accepted->record.hybrid.work==parent_record.hybrid.work &&
                accepted->record.hybrid.proven_work==parent_record.hybrid.proven_work &&
                accepted->record.hybrid.stake.count==1 &&
                accepted->eligibility==std::vector<CAmount>{0,COIN,stake_eligible,0},"authenticated hybrid stake");
            Require(!CheckHybridCandidate(policy,params,parent,view,stake,undo,{}),"reject unsigned stake header");
            auto wrong=block_sig;
            wrong.back()^=1;
            Require(!CheckHybridCandidate(policy,params,parent,view,stake,undo,wrong),"reject invalid signature");
            Require(!AccountWorkBlock(policy.reward,parent_record,stake,HEIGHT,undo),"no stake as work reward");
            stake_record=accepted->record;
            Require(CompareHybridCandidates(stake_record,parent_record)==1,"stake extension of same work anchor");
            // Ordering-only synthetic scores: no proof/branch admission claim.
            const arith_uint256 score=UintToArith256(stake_record.hybrid.proven_work);
            const uint256 low{1},high{2};
            Require(CompareFoundingOrder(score,low,1000,high,score,high,1,low)==-1,
                "longer stake suffix cannot override distinct equal-work anchor");
            Require(CompareFoundingOrder(score,low,1000,high,score,low,999,low)==1,
                "longer stake suffix within common anchor");
            Require(CompareFoundingOrder(score,low,1000,high,score,low,1000,low)==1 &&
                CompareFoundingOrder(score,low,1000,low,score,low,1000,high)==-1,
                "stable symmetric equal-height tie");
            Require(CompareFoundingOrder(score+arith_uint256{1},low,1,low,score,high,1000,high)==1,
                "greater work overrides anchor and height");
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
                view.GetCoin(stake_reward)->stake_eligible==stake_eligible &&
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
                view.GetCoin(stake_reward)->stake_eligible==stake_eligible,"idempotent stake replay");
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
            const auto work_plan=PlanReward(policy.reward.limits,stake_record.issued,HEIGHT+1,ProofKind::Work,400);
            Require(work_plan && work_plan->gross>0 && work_plan->accounted.development_fees==2,"work reward plan");
            const auto built_work=BuildWorkReward(policy.reward,stake_record,HEIGHT+1,400,script);
            Require(built_work.has_value(),"construct native mining template");
            work.vtx.push_back(MakeTransactionRef(*built_work));
            expected_work_eligible=work_plan->accounted.public_subsidy+98;
            CMutableTransaction payment;
            payment.vin.resize(1);
            payment.vin[0].prevout=fee_input;
            payment.vout.emplace_back(600,CScript()<<OP_TRUE);
#ifdef UMINTA_TEST_PROTECTED
            namespace ptx=profundus::tx;
            const std::array inputs{ptx::Prevout{Bytes(fee_input.hash.ToUint256()),fee_input.n,1000,
                ptx::Bytes(fee_script.data(),fee_script.size()),payment.vin[0].nSequence}};
            const auto& pay_script=payment.vout[0].scriptPubKey;
            const std::array outputs{ptx::Output{600,ptx::Bytes(pay_script.data(),pay_script.size())}};
            ptx::Digest digest{},bound{};
            Require(ptx::transaction_commitment(chain,payment.version,inputs,outputs,payment.nLockTime,digest)==ptx::Result::ok,
                "protected payment commitment");
            Require(ptx::spending_commitment(digest,0,1,bound)==ptx::Result::ok,"protected input commitment");
            const auto signed_bytes=profundus::wallet::sign_candidate(chain,commitment,bound,wrapping.bytes,protected_key->encrypted);
            Require(signed_bytes.has_value(),"sign actual hybrid payment");
            const auto fields=ptx::parse_witness(*signed_bytes);
            Require(fields.has_value(),"parse hybrid witness");
            for(const auto field:{fields->classical_key,fields->pq_key,fields->classical_signature,fields->pq_signature})
                payment.vin[0].scriptWitness.stack.emplace_back(field.begin(),field.end());
#endif
            work.vtx.push_back(MakeTransactionRef(payment));
            Require(PrepareFoundingWitness(work) && CheckFoundingWitness(work),"native witness commitment");
#ifdef UMINTA_TEST_PROTECTED
            CBlock corrupted=work;
            CMutableTransaction bad_payment(payment);
            bad_payment.vin[0].scriptWitness.stack[3][0]^=1;
            corrupted.vtx[1]=MakeTransactionRef(bad_payment);
            Require(!CheckFoundingWitness(corrupted),"reject uncommitted witness mutation");
            // Recommit the bad signature so rejection must not depend solely
            // on the witness-merkle mismatch.
            corrupted.vtx[0]=MakeTransactionRef(*built_work);
            Require(PrepareFoundingWitness(corrupted),"recommit invalid signature fixture");
            corrupted.hashMerkleRoot=BlockMerkleRoot(corrupted);
            bool corrupt_solved=false;
            for(int attempt=0;attempt<64;++attempt,++corrupted.nNonce) {
                const auto digest=xnuva::consensus_pow::CalculateContextualPoWHash(corrupted,&stake_index,params);
                if(digest && CheckProofOfWorkImpl(*digest,corrupted.nBits,params)) {corrupt_solved=true;break;}
            }
            Require(corrupt_solved && CheckFoundingWitness(corrupted),"invalid authorization with valid RandomX and witness commitment");
            Require(!ConnectHybridCoins(policy,params,stake_index,view,corrupted,{},flags) &&
                view.GetCoin(fee_input).has_value() && view.GetBestBlock()==stake_record.block,
                "reject invalid protected authorization without state change");
#endif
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
                verified->record.issued.mining==stake_record.issued.mining+work_plan->accounted.public_subsidy,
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
            const auto indexed=RecordedBlockCoins(policy.reward,stake_record,work_record,work,expected_work_undo);
            Require(indexed && indexed->subsidy==work_plan->gross && indexed->eligibility[0][0]==expected_work_eligible &&
                indexed->eligibility[1][0]==600,"index reconstructs reward and transfer provenance");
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
                view.GetCoin(reward_out)->stake_eligible==expected_work_eligible && !view.GetCoin(fee_input),"work replay");
            const auto original=view.GetCoin(reward_out);
            Require(original.has_value(),"reward commitment input");
            Coin altered=*original; altered.stake_eligible=0;
            MuHash3072 authentic,changed;
            ::kernel::ApplyCoinHash(authentic,reward_out,*original);
            ::kernel::ApplyCoinHash(changed,reward_out,altered);
            uint256 authentic_hash,changed_hash;
            authentic.Finalize(authentic_hash); changed.Finalize(changed_hash);
            Require(authentic_hash!=changed_hash,"UTXO commitment binds stake eligibility");
            ::kernel::RemoveCoinHash(authentic,reward_out,*original);
            MuHash3072 empty;uint256 empty_hash;
            authentic.Finalize(authentic_hash);empty.Finalize(empty_hash);
            Require(authentic_hash==empty_hash,"reversible provenance commitment");
            view.Flush();
        }
        {
            CCoinsViewDB db(dbparams,{});
            Require(db.GetBestBlock()==work_record.block &&
                db.GetIssuanceAt(work_record.block)==work_record &&
                db.GetIssuanceAt(stake_record.block)==stake_record,"reopen authenticated hybrid metadata");
            const auto coin=db.GetCoin(reward_out);
            Require(coin && coin->stake_eligible==expected_work_eligible,"reopen work reward provenance");
            Require(CompareHybridCandidates(*db.GetIssuanceAt(work_record.block),
                *db.GetIssuanceAt(stake_record.block))==1,"persistent work-only score");
        }
        std::cout<<"PASS: producer reward plans, native hybrid transitions, witness and protected authorization, provenance index reconstruction and UTXO commitment\n";
        return 0;
    } catch(const std::exception& e) {
        std::cerr<<"FAIL: "<<e.what()<<'\n';
        return 1;
    }
}
