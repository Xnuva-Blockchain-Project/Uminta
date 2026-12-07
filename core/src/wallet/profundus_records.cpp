// SPDX-License-Identifier: MIT
#include <wallet/profundus_records.h>
#include <wallet/wallet.h>
#include <wallet/crypter.h>
#include <wallet/walletdb.h>
#include <kernel/regtest_genesis_vector.h>
#include <crypto/hmac_sha256.h>
#include <kernel/chainparams.h>
#include <validation.h>
#include <random.h>
#include <coins.h>
#include <consensus/tx_check.h>
#include <consensus/consensus.h>
#include <txmempool.h>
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
    return expected && chain==Raw(*expected);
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
    validation::LabEncoding encoding) noexcept {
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
            if(!coin || coin->IsSpent() || coin->IsCoinBase() ||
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
    if(!MoneyRange(value) || !MoneyRange(total) || value>MAX_MONEY-total) return false;
    total+=value;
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
