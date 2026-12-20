// SPDX-License-Identifier: MIT
#include <wallet/profundus_records.h>
#include <wallet/wallet.h>
#include <wallet/crypter.h>
#include <wallet/walletdb.h>
#include <kernel/regtest_genesis_vector.h>
#include <chain_identity_security.h>
#include <consensus/founding_producer.h>
#include <consensus/merkle.h>
#include <interfaces/chain.h>
#include <util/time.h>
#include <limits>
#include <crypto/hmac_sha256.h>
#include <kernel/chainparams.h>
#include <validation.h>
#include <random.h>
#include <coins.h>
#include <consensus/tx_check.h>
#include <consensus/consensus.h>
#include <txmempool.h>
#include <policy/policy.h>
#include <script/interpreter.h>
#include <set>
#include <consensus/tx_verify.h>
#include <consensus/validation.h>
#include <algorithm>

namespace profundus::wallet_native {
namespace {
tx::Digest Raw(const uint256& value)
{
    tx::Digest out{};
    std::copy(value.begin(),value.end(),out.begin());
    return out;
}
bool IsCandidateChain(const tx::Digest& chain)
{
    const auto expected=uint256::FromHex(xnuva::founding::regtest::BLOCK_ID);
    if (expected && chain==Raw(*expected)) return true;
    // A production record must identify the independently pinned Uminta
    // genesis, never a caller-selected or donor identity. Currently held.
    // Structural recognition is not activation or signing permission.
    return chain==Raw(uint256{xnuva::founding::mainnet_candidate::GENESIS_BLOCK_ID});
}
std::optional<xnuva::founding::HybridPolicy> NativeWalletPolicy(const ChainstateManager& manager)
{
    const auto& params=manager.GetConsensus();
    const auto type=manager.GetParams().GetChainType();
    if (type==ChainType::REGTEST) return xnuva::founding::OperationalRegtestPolicy(params);
    if (type!=ChainType::MAIN || !params.founding_adaptive ||
        !params.founding_shield || !params.founding_shield->Valid() ||
        !IsCandidateChain(Raw(params.hashGenesisBlock))) return {};
    // This prepares the internal native path only; mainnet construction and
    // public wallet entry points remain held by their separate guards.
    return xnuva::founding::FoundingHybridPolicy(params);
}
bool Shape(const Record& record)
{
    constexpr std::array<unsigned char,4> magic{'P','R','F',1};
    return record.version==1 && IsCandidateChain(record.chain) &&
        std::any_of(record.commitment.begin(),record.commitment.end(),[](auto b){return b!=0;}) &&
        std::equal(magic.begin(),magic.end(),record.encrypted.begin()) &&
        std::equal(record.chain.begin(),record.chain.end(),record.encrypted.begin()+4) &&
        std::equal(record.commitment.begin(),record.commitment.end(),record.encrypted.begin()+36);
}
bool LocalEncryptedWallet(::wallet::CWallet& owner)
{
    AssertLockHeld(owner.cs_wallet);
    return owner.GetDatabase().Format()=="sqlite" &&
        owner.IsWalletFlagSet(::wallet::WALLET_FLAG_DESCRIPTORS) &&
        !owner.IsWalletFlagSet(::wallet::WALLET_FLAG_DISABLE_PRIVATE_KEYS) &&
        !owner.IsWalletFlagSet(::wallet::WALLET_FLAG_EXTERNAL_SIGNER) &&
        owner.HasEncryptionKeys() && owner.HaveCryptedKeys() && !owner.IsLocked();
}
::wallet::CKeyingMaterial Derive(const ::wallet::CKeyingMaterial& master,
    const Record& record)
{
    static constexpr unsigned char domain[]="UMTA-NATIVE-PROTECTED-WRAP-REGTEST-V1";
    ::wallet::CKeyingMaterial result(32);
    CHMAC_SHA256(master.data(),master.size()).Write(domain,sizeof(domain)-1)
        .Write(record.chain.data(),record.chain.size())
        .Write(record.commitment.data(),record.commitment.size()).Finalize(result.data());
    return result;
}
uint256 RecordIV(const Record& record)
{
    uint256 iv;
    std::copy(record.commitment.begin(),record.commitment.end(),iv.begin());
    return iv;
}
std::optional<wallet::PublicPair> Unwrap(const Record& record,
    const ::wallet::CKeyingMaterial& master,::wallet::CKeyingMaterial& wrap)
{
    if(master.size()!=32 || !Shape(record)) return {};
    const auto key=Derive(master,record);
    if(!::wallet::DecryptSecret(key,record.wrapped,RecordIV(record),wrap) ||
        wrap.size()!=32) return {};
    // The shared AEAD envelope authenticates the entire recovered keypair.
    // Successful CBC unpadding alone is never sufficient.
    return wallet::recover_public(record.chain,record.commitment,wrap,record.encrypted);
}
}

bool ValidateRecord(::wallet::DatabaseBatch& batch,bool flagged) noexcept
{
    try {
        if(!flagged) return !batch.Exists(RECORD_KEY);
        Record record;
        return batch.Read(RECORD_KEY,record) && Shape(record);
    } catch(...) {return false;}
}

std::optional<CScript> TrackedScript(::wallet::CWallet& owner) noexcept
{
    try {
        AssertLockHeld(owner.cs_wallet);
        if (!owner.IsWalletFlagSet(::wallet::WALLET_FLAG_UMINTA_PROTECTED_RECORD)) return {};
        auto batch=owner.GetDatabase().MakeBatch();
        Record record;
        if (!batch->Read(RECORD_KEY,record) || !Shape(record)) return {};
        return CScript()<<OP_2<<std::vector<unsigned char>(record.commitment.begin(),record.commitment.end());
    } catch(...) {return {};}
}

bool MarkCoverage(::wallet::CWallet& owner,const uint256& scanned_tip) noexcept
{
    try {
        AssertLockHeld(owner.cs_wallet);
        const auto script=TrackedScript(owner);
        if(!script || scanned_tip.IsNull()) return false;
        auto batch=owner.GetDatabase().MakeBatch();
        return batch->Write(std::string{"uminta-protected-coverage-v1"},std::make_pair(*script,scanned_tip));
    } catch(...) {return false;}
}

std::optional<wallet::PublicPair> CreateRecord(::wallet::CWallet& owner,const uint256& genesis) noexcept
{
    try {
        LOCK(owner.cs_wallet);
        const auto chain=Raw(genesis);
        if(!IsCandidateChain(chain) || !LocalEncryptedWallet(owner) ||
            owner.IsWalletFlagSet(::wallet::WALLET_FLAG_UMINTA_PROTECTED_RECORD)) return {};
        std::optional<wallet::PublicPair> result;
        const auto flags=owner.GetWalletFlags() | ::wallet::WALLET_FLAG_UMINTA_PROTECTED_RECORD;
        const bool ok=owner.WithEncryptionKey([&](const ::wallet::CKeyingMaterial& master){
            if(master.size()!=32) return false;
            ::wallet::CKeyingMaterial wrap(32);
            GetStrongRandBytes(wrap);
            const auto created=wallet::generate(chain,wrap);
            if(!created) return false;
            Record record;
            record.chain=chain;
            record.commitment=created->public_pair.commitment;
            record.encrypted=created->encrypted;
            const auto key=Derive(master,record);
            std::vector<unsigned char> ciphertext;
            if(!Shape(record) || !::wallet::EncryptSecret(key,wrap,RecordIV(record),ciphertext) ||
                ciphertext.size()!=record.wrapped.size()) return false;
            std::copy(ciphertext.begin(),ciphertext.end(),record.wrapped.begin());
            // Validate the exact persisted form before exposing a public key.
            ::wallet::CKeyingMaterial recovered;
            if(!Unwrap(record,master,recovered)) return false;
            auto batch=owner.GetDatabase().MakeBatch();
            if(!batch->TxnBegin()) return false;
            if(!ValidateRecord(*batch,false) ||
                !batch->Write(RECORD_KEY,record,false) ||
                !batch->Write(::wallet::DBKeys::FLAGS,flags) ||
                !batch->TxnCommit()) {
                if(batch->HasActiveTxn()) batch->TxnAbort();
                return false;
            }
            // The flag and record were committed in the same native DB
            // transaction. In-memory state follows only after commit.
            if(!owner.LoadWalletFlags(flags)) return false;
            result=created->public_pair;
            return true;
        });
        return ok?result:std::nullopt;
    } catch(...) {return {};}
}

std::optional<wallet::PublicPair> RecoverRecord(::wallet::CWallet& owner,const uint256& genesis) noexcept
{
    try {
        LOCK(owner.cs_wallet);
        const auto chain=Raw(genesis);
        if(!IsCandidateChain(chain) || !LocalEncryptedWallet(owner) ||
            !owner.IsWalletFlagSet(::wallet::WALLET_FLAG_UMINTA_PROTECTED_RECORD)) return {};
        Record record;
        {
            auto batch=owner.GetDatabase().MakeBatch();
            if(!batch->Read(RECORD_KEY,record) || record.chain!=chain || !Shape(record)) return {};
        }
        std::optional<wallet::PublicPair> result;
        const bool ok=owner.WithEncryptionKey([&](const ::wallet::CKeyingMaterial& master){
            ::wallet::CKeyingMaterial wrap;
            result=Unwrap(record,master,wrap);
            return result.has_value();
        });
        return ok?result:std::nullopt;
    } catch(...) {return {};}
}
std::optional<CBlock> BuildStakeCandidate(ChainstateManager& manager,
    ::wallet::CWallet& owner,const COutPoint& point) noexcept
{
    using namespace xnuva::founding;
    try {
        LOCK(cs_main);
        TRY_LOCK(owner.cs_wallet,wallet_lock);
        if (!wallet_lock) return {};
        const auto& params=manager.GetConsensus();
        const auto policy=NativeWalletPolicy(manager);
        if(!policy ||
            !LocalEncryptedWallet(owner) || !owner.HaveChain() ||
            !owner.IsWalletFlagSet(::wallet::WALLET_FLAG_UMINTA_PROTECTED_RECORD) ||
            point.IsNull() || owner.IsLockedCoin(point)) return {};
        auto& cs=manager.ActiveChainstate();
        auto* parent=cs.m_chain.Tip();
        auto* pool=cs.GetMempool();
        if(!parent || !pool || parent->nHeight==std::numeric_limits<int>::max() ||
            owner.chain().getBlockHash(0)!=params.hashGenesisBlock) return {};
        {
            LOCK(pool->cs);
            if(pool->GetConflictTx(point)) return {};
        }
        auto& coins=cs.CoinsTip();
        const auto principal=coins.GetCoin(point);
        const int height=parent->nHeight+1;
        if(!principal || principal->IsSpent() || !principal->ValidStakeEligibility() ||
            principal->stake_eligible<MINIMUM_STAKE_ATOMS ||
            principal->nHeight>static_cast<uint32_t>(parent->nHeight) ||
            int64_t{height}-principal->nHeight<STAKE_MATURITY_BLOCKS ||
            !IsProtectedStakeScript(principal->out.scriptPubKey) ||
            principal->out.scriptPubKey==policy->reward.development_script) return {};
        const auto issuance=coins.GetIssuanceAt(parent->GetBlockHash());
        if(!issuance || coins.GetBestBlock()!=parent->GetBlockHash()) return {};
        const auto bits=NextHybridBits(*policy,*issuance,HybridProof::Stake);
        const auto* origin=parent->GetAncestor(static_cast<int>(principal->nHeight));
        if(!bits || !origin) return {};
        Record record;
        {
            auto batch=owner.GetDatabase().MakeBatch();
            if(!batch->Read(RECORD_KEY,record) || !Shape(record) ||
                record.chain!=Raw(params.hashGenesisBlock)) return {};
        }
        const auto& script=principal->out.scriptPubKey;
        if(!std::equal(record.commitment.begin(),record.commitment.end(),script.begin()+2))
            return {};
        // Current slot only; never search future timestamps or change maturity.
        const int64_t time=GetTime() & ~int64_t{policy->stake_timestamp_mask};
        if(time<=parent->GetMedianTimePast() || time<origin->nTime ||
            time>std::numeric_limits<uint32_t>::max()) return {};
        xnuva::pos::Kernel kernel{Raw(issuance->hybrid.modifier),origin->nTime,
            Raw(point.hash.ToUint256()),point.n,static_cast<uint32_t>(time)};
        if(!StakeKernelMeetsTarget(kernel,*bits,policy->stake_limit,principal->stake_eligible)) return {};
        CBlock block;
        block.nVersion=static_cast<int32_t>(0x20000000U|STAKE_VERSION_BIT);
        block.hashPrevBlock=parent->GetBlockHash();
        block.nTime=static_cast<uint32_t>(time);
        block.nBits=*bits;
        CMutableTransaction cb;
        cb.vin.resize(1);
        cb.vin[0].prevout.SetNull();
        cb.vin[0].scriptSig=CScript()<<height<<OP_0;
        cb.vout.emplace_back(0,CScript()<<OP_RETURN);
        block.vtx.push_back(MakeTransactionRef(cb));
        auto reward=BuildStakeReward(policy->reward,*issuance,block,height,0,point,*principal,script);
        if(!reward) return {};
        // Neither digest is accepted from the caller. Both are constructed
        // here from the authenticated current UTXO and canonical reward plan.
        const bool signed_block=owner.WithEncryptionKey([&](const ::wallet::CKeyingMaterial& master){
            ::wallet::CKeyingMaterial wrap;
            if(!Unwrap(record,master,wrap)) return false;
            const std::array<tx::Prevout,1> inputs{{{Raw(point.hash.ToUint256()),point.n,
                static_cast<uint64_t>(principal->out.nValue),
                {script.data(),script.size()},reward->vin[0].nSequence}}};
            std::vector<tx::Output> outputs;
            for(const auto& output:reward->vout)
                outputs.push_back({static_cast<uint64_t>(output.nValue),
                    {output.scriptPubKey.data(),output.scriptPubKey.size()}});
            tx::Digest digest{},bound{};
            if(tx::transaction_commitment(record.chain,reward->version,inputs,outputs,
                reward->nLockTime,digest)!=tx::Result::ok ||
                tx::spending_commitment(digest,0,1,bound)!=tx::Result::ok) return false;
            const auto signed_input=wallet::sign_candidate(record.chain,record.commitment,
                bound,wrap,record.encrypted);
            if(!signed_input) return false;
            const auto fields=tx::parse_witness(*signed_input);
            if(!fields) return false;
            for(const auto field:{fields->classical_key,fields->pq_key,
                fields->classical_signature,fields->pq_signature})
                reward->vin[0].scriptWitness.stack.emplace_back(field.begin(),field.end());
            block.vtx.push_back(MakeTransactionRef(*reward));
            if(!PrepareFoundingWitness(block)) return false;
            block.hashMerkleRoot=BlockMerkleRoot(block);
            const auto signature=wallet::sign_candidate(record.chain,record.commitment,
                Raw(ProtectedStakeHeaderDigest(params.hashGenesisBlock,block)),wrap,record.encrypted);
            if(!signature || signature->size()!=PROTECTED_STAKE_WITNESS_BYTES) return false;
            block.stake_signature.assign(signature->begin(),signature->end());
            return true;
        });
        if(!signed_block || owner.IsLocked() ||
            !TestBlockValidity(cs,block,true,true).IsValid()) return {};
        // Do not submit, change wallet balances or flush UTXOs.
        return block;
    } catch(...) {return {};}
}
} // namespace profundus::wallet_native

namespace profundus::wallet_lab {
RecordKey Key(const tx::Digest& chain,const tx::Digest& commitment) {
    return {"profundus-lab-envelope-v1",{chain,commitment}};
}
bool Store(::wallet::DatabaseBatch& batch,const tx::Digest& chain,
    const tx::Digest& commitment,tx::Bytes wrapping_key,const wallet::Envelope& encrypted) noexcept {
    try {
        if(!batch.HasActiveTxn() ||
           !wallet::recover_public(chain,commitment,wrapping_key,encrypted)) return false;
        return batch.Write(Key(chain,commitment),Record{1,encrypted},false);
    } catch(...) { return false; }
}
std::optional<Record> ReadEncrypted(::wallet::DatabaseBatch& batch,
    const tx::Digest& chain,const tx::Digest& commitment) noexcept {
    try {
        Record record;
        if(!batch.Read(Key(chain,commitment),record)) return std::nullopt;
        return record;
    } catch(...) { return std::nullopt; }
}
std::optional<wallet::PublicPair> Recover(::wallet::DatabaseBatch& batch,
    const tx::Digest& chain,const tx::Digest& commitment,tx::Bytes wrapping_key) noexcept {
    const auto record=ReadEncrypted(batch,chain,commitment);
    if(!record) return std::nullopt;
    return wallet::recover_public(chain,commitment,wrapping_key,record->encrypted);
}
std::optional<std::vector<std::uint8_t>> Sign(::wallet::DatabaseBatch& batch,
    const tx::Digest& chain,const tx::Digest& commitment,const tx::Digest& spending,
    tx::Bytes wrapping_key) noexcept {
    const auto record=ReadEncrypted(batch,chain,commitment);
    if(!record) return std::nullopt;
    return wallet::sign_candidate(chain,commitment,spending,wrapping_key,record->encrypted);
}

std::optional<SpendPreview> PreviewSpend(
    const CTransaction& transaction,const CCoinsViewCache& coins,
    const uint256& genesis,int spend_height,const tx::Digest& commitment,
    validation::LabEncoding encoding,bool allow_mature_coinbase) noexcept {
    try {
        if(genesis.IsNull() || spend_height<=0 || !validation::known_encoding(encoding) ||
           transaction.IsCoinBase() || transaction.vin.empty() || transaction.vout.empty() ||
           transaction.vin.size()>tx::MAX_RECORDS || transaction.vout.size()>tx::MAX_RECORDS)
            return std::nullopt;
        const auto tip=coins.GetBestBlock();
        if(tip.IsNull()) return std::nullopt;
        // Reuse native duplicate-input, output-range and fee checks.
        TxValidationState state;
        if(!CheckTransaction(transaction,state)) return std::nullopt;
        std::vector<CTxOut> previous;
        previous.reserve(transaction.vin.size());
        for(const auto& input:transaction.vin) {
            if(!input.scriptSig.empty() || !input.scriptWitness.IsNull()) return std::nullopt;
            const auto coin=coins.GetCoin(input.prevout);
            if(!coin || coin->IsSpent() || (coin->IsCoinBase() && !allow_mature_coinbase) ||
               coin->nHeight>=static_cast<unsigned>(spend_height) ||
               !MoneyRange(coin->out.nValue)) return std::nullopt;
            const auto& script=coin->out.scriptPubKey;
            if(!validation::protected_script({script.data(),script.size()},encoding) ||
               !std::equal(commitment.begin(),commitment.end(),script.begin()+2))
                return std::nullopt;
            previous.push_back(coin->out);
        }
        CAmount fee{};
        if(!Consensus::CheckTxInputs(transaction,state,coins,spend_height,fee)) return std::nullopt;
        std::vector<tx::Prevout> inputs;
        std::vector<tx::Output> outputs;
        inputs.reserve(transaction.vin.size());
        outputs.reserve(transaction.vout.size());
        for(std::size_t i=0;i<transaction.vin.size();++i) {
            const auto& in=transaction.vin[i];
            const auto& coin=previous[i];
            tx::Digest raw{};
            const auto hash=in.prevout.hash.ToUint256();
            std::copy(hash.begin(),hash.end(),raw.begin());
            inputs.push_back({raw,in.prevout.n,static_cast<std::uint64_t>(coin.nValue),
                {coin.scriptPubKey.data(),coin.scriptPubKey.size()},in.nSequence});
        }
        for(const auto& out:transaction.vout)
            outputs.push_back({static_cast<std::uint64_t>(out.nValue),
                {out.scriptPubKey.data(),out.scriptPubKey.size()}});
        tx::Digest chain{},digest{};
        std::copy(genesis.begin(),genesis.end(),chain.begin());
        if(tx::transaction_commitment(chain,transaction.version,inputs,outputs,
            transaction.nLockTime,digest)!=tx::Result::ok || coins.GetBestBlock()!=tip)
            return std::nullopt;
        return SpendPreview{chain,commitment,digest,tip,spend_height,fee,encoding};
    } catch(...) { return std::nullopt; }
}
std::optional<CMutableTransaction> SignApprovedSpend(
    ::wallet::DatabaseBatch& batch,const CTransaction& unsigned_tx,
    const CCoinsViewCache& coins,const uint256& genesis,int spend_height,
    const SpendPreview& approved,CAmount max_fee,tx::Bytes wrapping_key) noexcept {
    try {
        if(!MoneyRange(max_fee) || wrapping_key.size()!=32) return std::nullopt;
        const auto current=PreviewSpend(unsigned_tx,coins,genesis,spend_height,
            approved.commitment,approved.encoding);
        if(!current || *current!=approved || current->fee>max_fee) return std::nullopt;
        // Read one encrypted record for the entire attempt, so the inputs
        // cannot be signed against different database snapshots.
        const auto record=ReadEncrypted(batch,current->chain,current->commitment);
        if(!record) return std::nullopt;
        CMutableTransaction staged(unsigned_tx);
        for(std::uint32_t i=0;i<staged.vin.size();++i) {
            tx::Digest bound{};
            if(tx::spending_commitment(current->transaction_digest,i,
                static_cast<std::uint32_t>(staged.vin.size()),bound)!=tx::Result::ok)
                return std::nullopt;
            const auto witness=wallet::sign_candidate(current->chain,current->commitment,
                bound,wrapping_key,record->encrypted);
            if(!witness) return std::nullopt;
            const auto fields=tx::parse_witness(*witness);
            if(!fields) return std::nullopt;
            for(const auto field:{fields->classical_key,fields->pq_key,
                                  fields->classical_signature,fields->pq_signature})
                staged.vin[i].scriptWitness.stack.emplace_back(field.begin(),field.end());
        }
        // The caller holds the relevant locks; also reject observed drift
        // before releasing the complete candidate transaction.
        const auto after=PreviewSpend(unsigned_tx,coins,genesis,spend_height,
            approved.commitment,approved.encoding);
        if(!after || *after!=approved) return std::nullopt;
        return staged;
    } catch(...) { return std::nullopt; }
}

namespace {
// Fixed-size fixture wrapper. Independently random per-record envelope
// key is wrapped with a domain-separated native master-derived key;
// inner AEAD authenticates recovery (CBC padding alone never suffices).
using WrappedKey=std::array<unsigned char,48>;
struct WrappedRecord {
    std::uint32_t version{1};
    WrappedKey ciphertext{};
    template<typename Stream> void Serialize(Stream& s) const { s << version << ciphertext; }
    template<typename Stream> void Unserialize(Stream& s) {
        s >> version >> ciphertext;
        if(version!=1 || !s.empty()) throw std::ios_base::failure("invalid fixture wrapping record");
    }
};
RecordKey WrapKey(const tx::Digest& chain,const tx::Digest& commitment) {
    return {"profundus-lab-wrap-v1",{chain,commitment}};
}
bool FixtureScope(ChainstateManager& manager,::wallet::CWallet& owner,::wallet::WalletDatabase& sidecar) {
    AssertLockHeld(cs_main);
    AssertLockHeld(owner.cs_wallet);
    return manager.m_options.profundus_regtest_enforcement &&
        manager.GetParams().GetChainType()==ChainType::REGTEST &&
        !owner.HaveChain() && &owner.GetDatabase()!=&sidecar &&
        owner.GetDatabase().Filename()!=sidecar.Filename() &&
        owner.HasEncryptionKeys() && owner.HaveCryptedKeys() &&
        !owner.IsWalletFlagSet(::wallet::WALLET_FLAG_DISABLE_PRIVATE_KEYS) &&
        !owner.IsWalletFlagSet(::wallet::WALLET_FLAG_EXTERNAL_SIGNER);
}
bool Allowed(ChainstateManager& manager,::wallet::CWallet& owner,::wallet::WalletDatabase& sidecar) {
    return FixtureScope(manager,owner,sidecar) && !owner.IsLocked();
}
bool Matches(const CScript& script,const tx::Digest& commitment) {
    return validation::protected_script({script.data(),script.size()},validation::LabEncoding::regtest_v2) &&
        std::equal(commitment.begin(),commitment.end(),script.begin()+2);
}
tx::Digest Chain(const ChainstateManager& manager) {
    tx::Digest chain{};
    const auto& genesis=manager.GetConsensus().hashGenesisBlock;
    std::copy(genesis.begin(),genesis.end(),chain.begin());
    return chain;
}
::wallet::CKeyingMaterial DeriveFixtureKey(const ::wallet::CKeyingMaterial& master,
    const tx::Digest& chain,const tx::Digest& commitment) {
    static constexpr unsigned char domain[]="XNUVA-PROFUNDUS-REGTEST-OUTER-WRAP-V1";
    ::wallet::CKeyingMaterial result(32);
    CHMAC_SHA256(master.data(),master.size()).Write(domain,sizeof(domain)-1)
        .Write(chain.data(),chain.size()).Write(commitment.data(),commitment.size()).Finalize(result.data());
    return result;
}
uint256 IV(const tx::Digest& commitment) {
    uint256 value;
    std::copy(commitment.begin(),commitment.end(),value.begin());
    return value;
}
bool RecoverWrap(::wallet::DatabaseBatch& batch,const ::wallet::CKeyingMaterial& master,
    const tx::Digest& chain,const tx::Digest& commitment,::wallet::CKeyingMaterial& wrap) {
    WrappedRecord record;
    if(master.size()!=32 || !batch.Read(WrapKey(chain,commitment),record)) return false;
    const auto key=DeriveFixtureKey(master,chain,commitment);
    return ::wallet::DecryptSecret(key,record.ciphertext,IV(commitment),wrap) &&
           wrap.size()==32 && Recover(batch,chain,commitment,wrap).has_value();
}
std::optional<SpendPreview> CurrentPreview(ChainstateManager& manager,::wallet::CWallet& owner,
    const CTransaction& tx,const tx::Digest& commitment) {
    AssertLockHeld(cs_main);
    AssertLockHeld(owner.cs_wallet);
    auto& cs=manager.ActiveChainstate();
    auto* tip=cs.m_chain.Tip();
    auto* pool=cs.GetMempool();
    if(!tip || !pool || !CheckFinalTxAtTip(*tip,tx)) return std::nullopt;
    {
        LOCK(pool->cs);
        for(const auto& input:tx.vin)
            if(owner.IsLockedCoin(input.prevout) || pool->GetConflictTx(input.prevout))
                return std::nullopt;
    }
    auto preview=PreviewSpend(tx,cs.CoinsTip(),manager.GetConsensus().hashGenesisBlock,
        tip->nHeight+1,commitment,validation::LabEncoding::regtest_v2);
    if(!preview) return std::nullopt;
    const auto points=CalculateLockPointsAtTip(tip,cs.CoinsTip(),tx);
    if(!points || !CheckSequenceLocksAtTip(tip,*points)) return std::nullopt;
    return preview;
}
}
std::optional<wallet::PublicPair> CreateWalletRecord(ChainstateManager& manager,
    ::wallet::CWallet& owner,::wallet::WalletDatabase& sidecar) noexcept {
    try {
        LOCK2(cs_main,owner.cs_wallet);
        if(!Allowed(manager,owner,sidecar)) return std::nullopt;
        const auto chain=Chain(manager);
        std::optional<wallet::PublicPair> result;
        const bool ok=owner.WithEncryptionKey([&](const ::wallet::CKeyingMaterial& master) {
            if(master.size()!=32) return false;
            ::wallet::CKeyingMaterial wrap(32);
            GetStrongRandBytes(wrap);
            const auto created=wallet::generate(chain,wrap);
            if(!created) return false;
            const auto& commitment=created->public_pair.commitment;
            const auto key=DeriveFixtureKey(master,chain,commitment);
            std::vector<unsigned char> cipher;
            if(!::wallet::EncryptSecret(key,wrap,IV(commitment),cipher) || cipher.size()!=48) return false;
            WrappedRecord record;
            std::copy(cipher.begin(),cipher.end(),record.ciphertext.begin());
            auto batch=sidecar.MakeBatch();
            if(!batch->TxnBegin()) return false;
            if(!batch->Write(WrapKey(chain,commitment),record,false) ||
                !Store(*batch,chain,commitment,wrap,created->encrypted) || !batch->TxnCommit()) {
                if(batch->HasActiveTxn()) batch->TxnAbort();
                return false;
            }
            result=created->public_pair;
            return true;
        });
        return ok?result:std::nullopt;
    } catch(...) { return std::nullopt; }
}
std::optional<SpendPreview> PreviewWalletSpend(ChainstateManager& manager,
    ::wallet::CWallet& owner,::wallet::WalletDatabase& sidecar,
    const CTransaction& unsigned_tx,const tx::Digest& commitment) noexcept {
    try {
        LOCK2(cs_main,owner.cs_wallet);
        if(!Allowed(manager,owner,sidecar)) return std::nullopt;
        std::optional<SpendPreview> preview;
        const bool ok=owner.WithEncryptionKey([&](const ::wallet::CKeyingMaterial& master) {
            auto batch=sidecar.MakeBatch();
            ::wallet::CKeyingMaterial wrap;
            if(!RecoverWrap(*batch,master,Chain(manager),commitment,wrap)) return false;
            preview=CurrentPreview(manager,owner,unsigned_tx,commitment);
            return preview.has_value();
        });
        return ok?preview:std::nullopt;
    } catch(...) { return std::nullopt; }
}
std::optional<CMutableTransaction> SignWalletSpend(ChainstateManager& manager,
    ::wallet::CWallet& owner,::wallet::WalletDatabase& sidecar,
    const CTransaction& unsigned_tx,const SpendPreview& approved,CAmount max_fee) noexcept {
    try {
        LOCK2(cs_main,owner.cs_wallet);
        if(!Allowed(manager,owner,sidecar)) return std::nullopt;
        const auto current=CurrentPreview(manager,owner,unsigned_tx,approved.commitment);
        if(!current || *current!=approved) return std::nullopt;
        std::optional<CMutableTransaction> result;
        const bool ok=owner.WithEncryptionKey([&](const ::wallet::CKeyingMaterial& master) {
            auto batch=sidecar.MakeBatch();
            ::wallet::CKeyingMaterial wrap;
            if(!RecoverWrap(*batch,master,current->chain,current->commitment,wrap)) return false;
            result=SignApprovedSpend(*batch,unsigned_tx,manager.ActiveChainstate().CoinsTip(),
                manager.GetConsensus().hashGenesisBlock,current->spend_height,*current,max_fee,wrap);
            return result.has_value();
        });
        return ok?result:std::nullopt;
    } catch(...) { return std::nullopt; }
}

namespace {
bool VerifyOwnership(::wallet::CWallet& owner,::wallet::WalletDatabase& sidecar,
    const tx::Digest& chain,const tx::Digest& commitment) {
    if(owner.IsLocked()) return false;
    return owner.WithEncryptionKey([&](const ::wallet::CKeyingMaterial& master) {
        auto batch=sidecar.MakeBatch();
        ::wallet::CKeyingMaterial wrap;
        return RecoverWrap(*batch,master,chain,commitment,wrap);
    });
}
bool AddAmount(CAmount& total,CAmount value) {
    const auto sum=xnuva::amount::CheckedAdd(total,value,MAX_MONEY);
    if(!sum) return false;
    total=*sum;
    return true;
}
std::optional<MigrationPreview> MigrationAtTip(ChainstateManager& manager,::wallet::CWallet& owner,
    const CTransaction& transaction,const tx::Digest& commitment) {
    AssertLockHeld(cs_main);
    AssertLockHeld(owner.cs_wallet);
    auto& cs=manager.ActiveChainstate();
    auto* tip=cs.m_chain.Tip();
    auto* pool=cs.GetMempool();
    if(!tip || !pool || transaction.IsCoinBase() || transaction.vin.size()!=1 ||
        transaction.vout.empty() || transaction.vout.size()>2 ||
        !CheckFinalTxAtTip(*tip,transaction)) return std::nullopt;
    const auto& input=transaction.vin[0];
    if(!input.scriptSig.empty() || !input.scriptWitness.IsNull() ||
        owner.IsLockedCoin(input.prevout)) return std::nullopt;
    const auto coin=cs.CoinsTip().GetCoin(input.prevout);
    if(!coin || coin->IsSpent() || coin->IsCoinBase() ||
        coin->nHeight>static_cast<unsigned>(tip->nHeight) ||
        !owner.IsMine(coin->out.scriptPubKey) ||
        validation::protected_script({coin->out.scriptPubKey.data(),coin->out.scriptPubKey.size()},
            validation::LabEncoding::regtest_v2)) return std::nullopt;
    {
        LOCK(pool->cs);
        if(pool->GetConflictTx(input.prevout)) return std::nullopt;
    }
    TxValidationState state;
    CAmount fee{};
    if(!CheckTransaction(transaction,state) ||
        !Consensus::CheckTxInputs(transaction,state,cs.CoinsTip(),tip->nHeight+1,fee))
        return std::nullopt;
    const auto locks=CalculateLockPointsAtTip(tip,cs.CoinsTip(),transaction);
    if(!locks || !CheckSequenceLocksAtTip(tip,*locks)) return std::nullopt;
    CAmount protected_value=0,change=0;
    unsigned protected_count=0;
    for(const auto& output:transaction.vout) {
        if(output.nValue<=0) return std::nullopt;
        if(Matches(output.scriptPubKey,commitment)) {
            ++protected_count;
            if(!AddAmount(protected_value,output.nValue)) return std::nullopt;
        } else if(owner.IsMine(output.scriptPubKey) &&
            !validation::protected_script({output.scriptPubKey.data(),output.scriptPubKey.size()},
                validation::LabEncoding::regtest_v2)) {
            if(!AddAmount(change,output.nValue)) return std::nullopt;
        } else return std::nullopt;
    }
    if(protected_count!=1) return std::nullopt;
    return MigrationPreview{Chain(manager),commitment,tip->GetBlockHash(),transaction.GetHash(),
        tip->nHeight+1,coin->out.nValue,protected_value,change,fee};
}
}
std::optional<OwnershipSnapshot> InspectProtected(ChainstateManager& manager,::wallet::CWallet& owner,
    ::wallet::WalletDatabase& sidecar,const tx::Digest& commitment,const std::vector<COutPoint>& points) noexcept {
    try {
        LOCK2(cs_main,owner.cs_wallet);
        if(!FixtureScope(manager,owner,sidecar) || points.size()>tx::MAX_RECORDS) return std::nullopt;
        auto& cs=manager.ActiveChainstate();
        auto* tip=cs.m_chain.Tip();
        auto* pool=cs.GetMempool();
        if(!tip || !pool) return std::nullopt;
        const bool verified=VerifyOwnership(owner,sidecar,Chain(manager),commitment);
        OwnershipSnapshot snapshot{tip->GetBlockHash()};
        std::set<COutPoint> seen;
        LOCK(pool->cs);
        CAmount observed{};
        for(const auto& point:points) {
            if(!seen.insert(point).second) return std::nullopt;
            const auto coin=cs.CoinsTip().GetCoin(point);
            const bool reserved=pool->GetConflictTx(point)!=nullptr;
            if(coin && !coin->IsSpent() && Matches(coin->out.scriptPubKey,commitment)) {
                if(!AddAmount(observed,coin->out.nValue)) return std::nullopt;
                auto* bucket=&snapshot.available_verified;
                if(!verified) bucket=&snapshot.confirmed_unverified;
                else if(coin->IsCoinBase() && tip->nHeight+1-static_cast<int>(coin->nHeight)<COINBASE_MATURITY)
                    bucket=&snapshot.confirmed_immature;
                else if(reserved || owner.IsLockedCoin(point)) bucket=&snapshot.confirmed_reserved;
                if(!AddAmount(*bucket,coin->out.nValue)) return std::nullopt;
            } else if(const auto pending=pool->get(point.hash);
                pending && point.n<pending->vout.size() && Matches(pending->vout[point.n].scriptPubKey,commitment)) {
                // Pending outputs are observed only, never included in
                // available funds; a mempool descendant can reserve them.
                if(reserved) { ++snapshot.absent_or_unrelated; continue; }
                if(!AddAmount(observed,pending->vout[point.n].nValue) ||
                   !AddAmount(snapshot.pending_incoming,pending->vout[point.n].nValue)) return std::nullopt;
            } else ++snapshot.absent_or_unrelated;
        }
        return snapshot;
    } catch(...) { return std::nullopt; }
}
std::optional<MigrationPreview> PreviewMigration(ChainstateManager& manager,::wallet::CWallet& owner,
    ::wallet::WalletDatabase& sidecar,const CTransaction& unsigned_tx,const tx::Digest& commitment) noexcept {
    try {
        LOCK2(cs_main,owner.cs_wallet);
        if(!Allowed(manager,owner,sidecar) ||
           !VerifyOwnership(owner,sidecar,Chain(manager),commitment)) return std::nullopt;
        return MigrationAtTip(manager,owner,unsigned_tx,commitment);
    } catch(...) { return std::nullopt; }
}
std::optional<CMutableTransaction> SignMigration(ChainstateManager& manager,::wallet::CWallet& owner,
    ::wallet::WalletDatabase& sidecar,const CTransaction& unsigned_tx,const MigrationPreview& approved,
    CAmount max_fee) noexcept {
    try {
        LOCK2(cs_main,owner.cs_wallet);
        if(!Allowed(manager,owner,sidecar) || !MoneyRange(max_fee) ||
           !VerifyOwnership(owner,sidecar,Chain(manager),approved.commitment)) return std::nullopt;
        const auto current=MigrationAtTip(manager,owner,unsigned_tx,approved.commitment);
        if(!current || *current!=approved || current->fee>max_fee) return std::nullopt;
        const auto& point=unsigned_tx.vin[0].prevout;
        const auto coin=manager.ActiveChainstate().CoinsTip().GetCoin(point);
        if(!coin || coin->IsSpent()) return std::nullopt;
        std::map<COutPoint,Coin> coins{{point,*coin}};
        std::map<int,bilingual_str> errors;
        CMutableTransaction signed_tx(unsigned_tx);
        if(!owner.SignTransaction(signed_tx,coins,SIGHASH_ALL,errors)) return std::nullopt;
        CMutableTransaction stripped(signed_tx);
        for(auto& input:stripped.vin) { input.scriptSig.clear(); input.scriptWitness.stack.clear(); }
        if(CTransaction(stripped).GetHash()!=approved.unsigned_id) return std::nullopt;
        const auto after=MigrationAtTip(manager,owner,unsigned_tx,approved.commitment);
        if(!after || *after!=approved) return std::nullopt;
        return signed_tx;
    } catch(...) { return std::nullopt; }
}
}

namespace profundus::wallet_native {
namespace {
// Caller holds cs_main and a successfully acquired wallet lock. Use
// the existing preview implementation; only native custody opts into
// spending mature coinbases, still checked by Consensus::CheckTxInputs.
std::optional<wallet_lab::SpendPreview> NativePreview(ChainstateManager& manager,
    ::wallet::CWallet& owner,const CTransaction& transaction,const Record& record)
{
    AssertLockHeld(cs_main);
    AssertLockHeld(owner.cs_wallet);
    auto& cs=manager.ActiveChainstate();
    auto* tip=cs.m_chain.Tip();
    auto* pool=cs.GetMempool();
    if(!tip || !pool || tip->nHeight==std::numeric_limits<int>::max() ||
        !CheckFinalTxAtTip(*tip,transaction)) return {};
    const auto& shield=manager.GetConsensus().founding_shield;
    if (shield) {
        if (!shield->Valid() || !tx::charge(0,transaction.vin.size(),
            shield->protected_cost,shield->block_limit)) return {};
    } else if (transaction.vin.size()>2) return {}; // existing isolated budget
    {
        LOCK(pool->cs);
        for(const auto& in:transaction.vin)
            if(owner.IsLockedCoin(in.prevout) || pool->GetConflictTx(in.prevout)) return {};
    }
    const auto preview=wallet_lab::PreviewSpend(transaction,cs.CoinsTip(),
        manager.GetConsensus().hashGenesisBlock,tip->nHeight+1,record.commitment,
        validation::LabEncoding::regtest_v2,true);
    if(!preview) return {};
    const auto locks=CalculateLockPointsAtTip(tip,cs.CoinsTip(),transaction);
    if(!locks || !CheckSequenceLocksAtTip(tip,*locks)) return {};
    return preview;
}
std::optional<Record> NativeRecord(ChainstateManager& manager,::wallet::CWallet& owner)
{
    AssertLockHeld(cs_main);
    AssertLockHeld(owner.cs_wallet);
    if(!NativeWalletPolicy(manager) ||
        !LocalEncryptedWallet(owner) || !owner.HaveChain() ||
        !owner.IsWalletFlagSet(::wallet::WALLET_FLAG_UMINTA_PROTECTED_RECORD) ||
        owner.chain().getBlockHash(0)!=manager.GetConsensus().hashGenesisBlock) return {};
    auto batch=owner.GetDatabase().MakeBatch();
    Record record;
    if(!batch->Read(RECORD_KEY,record) || !Shape(record) ||
        record.chain!=Raw(manager.GetConsensus().hashGenesisBlock)) return {};
    return record;
}
}
std::optional<CMutableTransaction> BuildProtectedPayment(ChainstateManager& manager,
    ::wallet::CWallet& owner,const std::vector<COutPoint>& points,
    const CScript& destination,CAmount amount,CAmount fee) noexcept
{
    try {
        LOCK(cs_main);
        TRY_LOCK(owner.cs_wallet,wallet_lock);
        if (!wallet_lock || points.empty() || points.size()>tx::MAX_RECORDS ||
            destination.empty() || destination.IsUnspendable() ||
            !MoneyRange(amount) || amount==0 || !MoneyRange(fee) ||
            fee>MAX_MONEY-amount) return {};
        const auto record=NativeRecord(manager,owner);
        if (!record) return {};
        const bool verified=owner.WithEncryptionKey([&](const ::wallet::CKeyingMaterial& master){
            ::wallet::CKeyingMaterial wrap;
            return Unwrap(*record,master,wrap).has_value();
        });
        if (!verified) return {};
        const auto change=CScript()<<OP_2<<std::vector<unsigned char>(record->commitment.begin(),record->commitment.end());
        auto& coins=manager.ActiveChainstate().CoinsTip();
        CMutableTransaction payment;
        CAmount total{0};
        std::set<COutPoint> seen;
        for (const auto& point:points) {
            if (point.IsNull() || !seen.insert(point).second) return {};
            const auto coin=coins.GetCoin(point);
            if (!coin || coin->IsSpent() || coin->out.scriptPubKey!=change ||
                !MoneyRange(coin->out.nValue) || coin->out.nValue>MAX_MONEY-total) return {};
            total+=coin->out.nValue;
            payment.vin.emplace_back(point);
        }
        if (total<amount+fee) return {};
        payment.vout.emplace_back(amount,destination);
        if (const auto surplus=total-amount-fee; surplus>0)
            payment.vout.emplace_back(surplus,change);
        // Reuse native ownership, maturity, sequence, budget and reservation
        // checks. Never silently add a dust remainder to the requested fee.
        const auto preview=NativePreview(manager,owner,CTransaction(payment),*record);
        if (!preview || preview->fee!=fee) return {};
        const auto* pool=manager.ActiveChainstate().GetMempool();
        if (!pool || (fee>0 && !GetDust(CTransaction(payment),pool->m_opts.dust_relay_feerate).empty()))
            return {}; // reject unrelayable fee-bearing dust before approval
        return payment;
    } catch (...) { return {}; }
}
std::optional<wallet_lab::SpendPreview> PreviewSpend(ChainstateManager& manager,
    ::wallet::CWallet& owner,const CTransaction& transaction) noexcept
{
    try {
        LOCK(cs_main);
        TRY_LOCK(owner.cs_wallet,wallet_lock);
        if(!wallet_lock) return {};
        const auto record=NativeRecord(manager,owner);
        if(!record) return {};
        const bool verified=owner.WithEncryptionKey([&](const ::wallet::CKeyingMaterial& master){
            ::wallet::CKeyingMaterial wrap;
            return Unwrap(*record,master,wrap).has_value();
        });
        return verified?NativePreview(manager,owner,transaction,*record):std::nullopt;
    } catch(...) {return {};}
}
std::optional<CMutableTransaction> SignSpend(ChainstateManager& manager,
    ::wallet::CWallet& owner,const CTransaction& transaction,const uint256& approved_tip,
    const tx::Digest& approved_digest,CAmount max_fee) noexcept
{
    try {
        LOCK(cs_main);
        TRY_LOCK(owner.cs_wallet,wallet_lock);
        if(!wallet_lock || !MoneyRange(max_fee)) return {};
        const auto record=NativeRecord(manager,owner);
        if(!record) return {};
        const auto preview=NativePreview(manager,owner,transaction,*record);
        if(!preview || preview->tip!=approved_tip ||
            preview->transaction_digest!=approved_digest || preview->fee>max_fee) return {};
        CMutableTransaction staged(transaction);
        const bool signed_all=owner.WithEncryptionKey([&](const ::wallet::CKeyingMaterial& master){
            ::wallet::CKeyingMaterial wrap;
            if(!Unwrap(*record,master,wrap)) return false;
            for(uint32_t i=0;i<staged.vin.size();++i) {
                tx::Digest bound{};
                if(tx::spending_commitment(preview->transaction_digest,i,
                    static_cast<uint32_t>(staged.vin.size()),bound)!=tx::Result::ok) return false;
                const auto witness=wallet::sign_candidate(record->chain,record->commitment,
                    bound,wrap,record->encrypted);
                if(!witness) return false;
                const auto fields=tx::parse_witness(*witness);
                if(!fields) return false;
                for(const auto field:{fields->classical_key,fields->pq_key,
                    fields->classical_signature,fields->pq_signature})
                    staged.vin[i].scriptWitness.stack.emplace_back(field.begin(),field.end());
            }
            return true;
        });
        if(!signed_all || owner.IsLocked() ||
            NativePreview(manager,owner,transaction,*record)!=preview) return {};
        // Release no partial signature; the caller separately checks native
        // mempool policy before returning the complete transaction.
        return staged;
    } catch(...) {return {};}
}
std::optional<wallet_lab::OwnershipSnapshot> InspectOutputs(ChainstateManager& manager,
    ::wallet::CWallet& owner,const std::vector<COutPoint>& points) noexcept
{
    try {
        LOCK(cs_main);
        TRY_LOCK(owner.cs_wallet,wallet_lock);
        if(!wallet_lock || points.size()>tx::MAX_RECORDS) return {};
        const auto record=NativeRecord(manager,owner);
        if(!record) return {};
        const bool verified=owner.WithEncryptionKey([&](const ::wallet::CKeyingMaterial& master){
            ::wallet::CKeyingMaterial wrap;
            return Unwrap(*record,master,wrap).has_value();
        });
        if(!verified) return {};
        auto& cs=manager.ActiveChainstate();
        auto* tip=cs.m_chain.Tip();
        auto* pool=cs.GetMempool();
        if(!tip || !pool) return {};
        const auto script=CScript()<<OP_2<<std::vector<unsigned char>(record->commitment.begin(),record->commitment.end());
        wallet_lab::OwnershipSnapshot snapshot{tip->GetBlockHash()};
        std::set<COutPoint> seen;
        CAmount total{};
        auto add=[&](CAmount& bucket,CAmount value){
            if(!MoneyRange(value) || value>MAX_MONEY-total) return false;
            total+=value;bucket+=value;return true;
        };
        LOCK(pool->cs);
        for(const auto& point:points) {
            if(!seen.insert(point).second) return {};
            const bool reserved=pool->GetConflictTx(point)!=nullptr;
            const auto coin=cs.CoinsTip().GetCoin(point);
            if(coin && !coin->IsSpent() && coin->out.scriptPubKey==script) {
                auto* bucket=&snapshot.available_verified;
                if(coin->IsCoinBase() && int64_t{tip->nHeight}+1-coin->nHeight<COINBASE_MATURITY)
                    bucket=&snapshot.confirmed_immature;
                else if(reserved || owner.IsLockedCoin(point)) bucket=&snapshot.confirmed_reserved;
                if(!add(*bucket,coin->out.nValue)) return {};
            } else if(const auto pending=pool->get(point.hash);
                pending && point.n<pending->vout.size() && pending->vout[point.n].scriptPubKey==script && !reserved) {
                if(!add(snapshot.pending_incoming,pending->vout[point.n].nValue)) return {};
            } else ++snapshot.absent_or_unrelated;
        }
        return snapshot;
    } catch(...) {return {};}
}
}

namespace profundus::wallet_native {
std::optional<TrackedInventory> InspectTracked(ChainstateManager& manager,::wallet::CWallet& owner) noexcept
{
    try {
        LOCK(cs_main);
        TRY_LOCK(owner.cs_wallet,wallet_lock);
        if(!wallet_lock || owner.IsScanning()) return {};
        const auto script=TrackedScript(owner);
        if(!script || owner.IsMine(*script)) return {}; // no overlap with ordinary wallet accounting
        auto& cs=manager.ActiveChainstate();
        auto* tip=cs.m_chain.Tip();
        auto* pool=cs.GetMempool();
        if(!tip || !pool || owner.GetLastBlockHash()!=tip->GetBlockHash()) return {};
        std::vector<COutPoint> points,eligible;
        std::vector<std::pair<COutPoint,CAmount>> spendable;
        CAmount eligible_amount{0};
        size_t tracked{};
        LOCK(pool->cs);
        for(const auto& [id,wtx]:owner.mapWallet) {
            if(!wtx.tx) return {};
            for(uint32_t n=0;n<wtx.tx->vout.size();++n) {
                if(wtx.tx->vout[n].scriptPubKey!=*script) continue;
                ++tracked;
                COutPoint point(id,n);
                const auto coin=cs.CoinsTip().GetCoin(point);
                if(coin && !coin->IsSpent() && coin->out.scriptPubKey==*script) {
                    points.push_back(point);
                    if ((!coin->IsCoinBase() || int64_t{tip->nHeight}+1-coin->nHeight>=COINBASE_MATURITY) &&
                        !owner.IsLockedCoin(point) && !pool->GetConflictTx(point) &&
                        MoneyRange(coin->out.nValue) && coin->out.nValue>0)
                        spendable.emplace_back(point,coin->out.nValue);
                    if(coin->ValidStakeEligibility() &&
                        coin->stake_eligible>=xnuva::founding::MINIMUM_STAKE_ATOMS &&
                        int64_t{tip->nHeight}+1-coin->nHeight>=xnuva::founding::STAKE_MATURITY_BLOCKS &&
                        !owner.IsLockedCoin(point) && !pool->GetConflictTx(point)) {
                        if (!MoneyRange(coin->stake_eligible) || coin->stake_eligible>MAX_MONEY-eligible_amount) return {};
                        eligible_amount+=coin->stake_eligible;
                        eligible.push_back(point);
                    }
                } else if(const auto pending=pool->get(id);
                    pending && n<pending->vout.size() && pending->vout[n].scriptPubKey==*script &&
                    !pool->GetConflictTx(point)) points.push_back(point);
                if(points.size()>tx::MAX_RECORDS) return {};
            }
        }
        // Pending credits are read from the actual mempool at this same
        // snapshot, even if an asynchronous wallet notification is pending.
        std::set<COutPoint> seen(points.begin(),points.end());
        for(const auto& ref:pool->entryAll()) {
            const auto& pending=ref.get().GetTx();
            for(uint32_t n=0;n<pending.vout.size();++n) {
                if(pending.vout[n].scriptPubKey!=*script) continue;
                COutPoint point(pending.GetHash(),n);
                if(!pool->GetConflictTx(point) && seen.insert(point).second) points.push_back(point);
                if(points.size()>tx::MAX_RECORDS) return {};
            }
        }
        const auto balance=InspectOutputs(manager,owner,points);
        if(!balance || balance->tip!=tip->GetBlockHash()) return {};
        std::sort(eligible.begin(),eligible.end());
        std::sort(spendable.begin(),spendable.end(),[](const auto& a,const auto& b){return a.first<b.first;});
        CAmount available{0};
        for (const auto& entry:spendable) {
            if (entry.second>MAX_MONEY-available) return {};
            available+=entry.second;
        }
        if (available!=balance->available_verified) return {};
        std::pair<CScript,uint256> coverage;
        auto batch=owner.GetDatabase().MakeBatch();
        const auto* covered=batch->Read(std::string{"uminta-protected-coverage-v1"},coverage) &&
            coverage.first==*script ? manager.m_blockman.LookupBlockIndex(coverage.second):nullptr;
        return TrackedInventory{*balance,std::move(eligible),tracked,
            covered && cs.m_chain.Contains(covered),eligible_amount,std::move(spendable)};
    } catch(...) {return {};}
}
}
