// SPDX-License-Identifier: MIT
#include <node/profundus_adapter.h>
#include <node/miner.h>
#include <txmempool.h>
#include <wallet_keys.hpp>
#include <wallet/sqlite.h>
#include <wallet/crypter.h>
#include <wallet/wallet.h>
#include <wallet/context.h>
#include <addresstype.h>
#include <outputtype.h>
#include <rpc/server.h>
#include <univalue.h>
#include <wallet/profundus_records.h>
#include <kernel/regtest_genesis_vector.h>
#include <validation.h>
#include <consensus/consensus.h>
#include <util/translation.h>
#include <coins.h>
#include <checkqueue.h>
#include <consensus/validation.h>
#include <optional>
#include <vector>
#include <primitives/transaction.h>
#include <test/util/setup_common.h>
#include <openssl/crypto.h>
#include <openssl/rand.h>
#include <boost/test/unit_test.hpp>
#include <memory>
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <fstream>
#include <string_view>
#include <stdexcept>
#ifdef PROFUNDUS_TEST_QUEUED_IMPORT_FAULT
#include <atomic>
#include <openssl/core_names.h>
#include <openssl/evp.h>
#include <openssl/params.h>
namespace {
// Enabled only around the isolated candidate fixture; the owning scope
// ends after the adapter joins every queued job.
std::atomic<bool> fail_pq_import{false};
std::atomic<unsigned> injected_pq_imports{0};
struct ImportFaultScope {
    ImportFaultScope() { injected_pq_imports.store(0); fail_pq_import.store(true); }
    ~ImportFaultScope() { fail_pq_import.store(false); }
};
}
extern "C" int __real_EVP_PKEY_fromdata(EVP_PKEY_CTX*,EVP_PKEY**,int,OSSL_PARAM[]);
extern "C" int __wrap_EVP_PKEY_fromdata(EVP_PKEY_CTX* ctx,EVP_PKEY** key,int selection,OSSL_PARAM params[]) {
    if(fail_pq_import.load() && ctx && params &&
       EVP_PKEY_CTX_is_a(ctx,"ML-DSA-65") && selection==EVP_PKEY_PUBLIC_KEY) {
        const auto* p=OSSL_PARAM_locate_const(params,OSSL_PKEY_PARAM_PUB_KEY);
        if(p && p->data_size==profundus::pq::PUBLIC_KEY_BYTES) {
            ++injected_pq_imports;
            return 0;
        }
    }
    return __real_EVP_PKEY_fromdata(ctx,key,selection,params);
}
#endif

BOOST_FIXTURE_TEST_SUITE(profundus_adapter_tests, BasicTestingSetup)

// Changed-path custody test: no mining, blockchain bootstrap, or old sidecar
// campaign. Exercise one actual encrypted SQLite wallet and one backup file.
struct UmintaProtectedCustodySetup : BasicTestingSetup {
    UmintaProtectedCustodySetup()
        : BasicTestingSetup(ChainType::REGTEST,
            TestOpts{.extra_args={"-umintaqualification=1","-listen=0",
                                 "-networkactive=0","-maxconnections=0"}}) {}
};
BOOST_FIXTURE_TEST_CASE(native_protected_record_single_backup, UmintaProtectedCustodySetup)
{
    using namespace profundus;
    const auto genesis=uint256::FromHex(xnuva::founding::regtest::BLOCK_ID);
    BOOST_REQUIRE(genesis);
    ::wallet::WalletContext context;
    context.args=&m_args;
    m_args.ForceSetArg("-keypool","2");
    const auto source=m_path_root/"native-protected-record";
    const auto restored=m_path_root/"native-protected-restored";
    const auto damaged=m_path_root/"native-protected-damaged";
    for(const auto& dir:{source,restored,damaged}) BOOST_REQUIRE(fs::create_directory(dir));
    ::wallet::DatabaseOptions options;
    options.require_format=::wallet::DatabaseFormat::SQLITE;
    options.require_create=true;
    options.use_unsafe_sync=false;
    ::wallet::DatabaseStatus status{};
    bilingual_str error;
    std::vector<bilingual_str> warnings;
    auto open=[&](const fs::path& dir) {
        auto db=::wallet::MakeSQLiteDatabase(dir,options,status,error);
        BOOST_REQUIRE(db && status==::wallet::DatabaseStatus::SUCCESS);
        return db;
    };
    auto owner=::wallet::CWallet::CreateNew(context,"native-protected-record-test",
        open(source),::wallet::WALLET_FLAG_DESCRIPTORS,error,warnings);
    BOOST_REQUIRE(owner);
    const SecureString password{"disposable candidate wallet passphrase"};
    const SecureString replacement{"disposable changed wallet passphrase"};
    BOOST_CHECK(!wallet_native::CreateRecord(*owner,*genesis));
    BOOST_REQUIRE(owner->EncryptWallet(password));
    BOOST_CHECK(!wallet_native::CreateRecord(*owner,*genesis));
    BOOST_REQUIRE(owner->Unlock(password));
    BOOST_CHECK(!wallet_native::CreateRecord(*owner,uint256{1}));
    const auto pair=wallet_native::CreateRecord(*owner,*genesis);
    BOOST_REQUIRE(pair);
    BOOST_CHECK(owner->IsWalletFlagSet(::wallet::WALLET_FLAG_UMINTA_PROTECTED_RECORD));
    BOOST_CHECK(!wallet_native::CreateRecord(*owner,*genesis));
    const auto recovered=wallet_native::RecoverRecord(*owner,*genesis);
    BOOST_REQUIRE(recovered);
    BOOST_CHECK(recovered->commitment==pair->commitment);
    BOOST_CHECK(recovered->classical==pair->classical);
    BOOST_CHECK(recovered->post_quantum==pair->post_quantum);
    BOOST_REQUIRE(owner->ChangeWalletPassphrase(password,replacement));
    BOOST_REQUIRE(owner->Lock());
    BOOST_CHECK(!wallet_native::RecoverRecord(*owner,*genesis));
    BOOST_REQUIRE(owner->GetDatabase().Backup(fs::PathToString(::wallet::SQLiteDataFile(restored))));
    BOOST_REQUIRE(owner->GetDatabase().Backup(fs::PathToString(::wallet::SQLiteDataFile(damaged))));
    owner.reset();
    options.require_create=false;
    options.require_existing=true;
    owner=::wallet::CWallet::LoadExisting(context,"restored-protected-record",
        open(restored),error,warnings);
    BOOST_REQUIRE(owner);
    BOOST_CHECK(owner->IsLocked());
    BOOST_CHECK(!owner->Unlock(password));
    BOOST_REQUIRE(owner->Unlock(replacement));
    const auto reopened=wallet_native::RecoverRecord(*owner,*genesis);
    BOOST_REQUIRE(reopened);
    BOOST_CHECK(reopened->commitment==pair->commitment);
    BOOST_CHECK(reopened->classical==pair->classical);
    BOOST_CHECK(reopened->post_quantum==pair->post_quantum);
    BOOST_CHECK(!wallet_native::RecoverRecord(*owner,uint256{1}));
    BOOST_REQUIRE(owner->Lock());
    owner.reset();
    // Tamper only with a disposable backup. The mandatory marker must make
    // a missing protected record a hard load failure, not a silent omission.
    auto bad_db=open(damaged);
    {
        auto batch=bad_db->MakeBatch();
        BOOST_REQUIRE(batch->Erase(wallet_native::RECORD_KEY));
    }
    auto invalid=::wallet::CWallet::LoadExisting(context,"missing-protected-record",
        std::move(bad_db),error,warnings);
    BOOST_CHECK(!invalid);
}
BOOST_AUTO_TEST_CASE(native_coins_view_recovery_and_spend)
{
    using namespace profundus;
    struct WrappingKey {
        std::array<std::uint8_t,32> bytes{};
        ~WrappingKey(){OPENSSL_cleanse(bytes.data(),bytes.size());}
    } wrapping;
    BOOST_REQUIRE(RAND_priv_bytes(wrapping.bytes.data(),32)==1);
    uint256 genesis{}, txid{};
    genesis.begin()[0]=7;
    txid.begin()[0]=9;
    tx::Digest chain{}, raw_txid{};
    std::copy(genesis.begin(),genesis.end(),chain.begin());
    std::copy(txid.begin(),txid.end(),raw_txid.begin());
    const auto created=profundus::wallet::generate(chain,wrapping.bytes);
    BOOST_REQUIRE(created.has_value());
    const auto& commitment=created->public_pair.commitment;
    // F2O: exercise the real wallet DB backend on disposable fixture
    // directories only. These keys are test labels, not wallet record
    // names or a production schema. F2P wraps the disposable wrapping key
    // through the existing native wallet crypter, for a laboratory recovery
    // exercise only. No production KDF or record format is chosen.
    const auto source_dir=m_path_root/"profundus-fixture-source";
    const auto backup_dir=m_path_root/"profundus-fixture-backup";
    BOOST_REQUIRE(fs::create_directory(source_dir));
    BOOST_REQUIRE(fs::create_directory(backup_dir));
    ::wallet::DatabaseOptions options;
    options.require_format=::wallet::DatabaseFormat::SQLITE;
    options.require_create=true;
    options.use_unsafe_sync=false;
    ::wallet::DatabaseStatus status{};
    bilingual_str error;
    const auto record_key=wallet_lab::Key(chain,commitment);
    const std::string aborted_key="profundus-fixture-uncommitted";
    const std::string wrap_record_key="profundus-fixture-wrapped-key";
    const SecureString passphrase{"disposable Profundus fixture passphrase"};
    const SecureString wrong_passphrase{"different disposable fixture passphrase"};
    {
        ::wallet::CMasterKey wrapped;
        wrapped.vchSalt.resize(::wallet::WALLET_CRYPTO_SALT_SIZE);
        BOOST_REQUIRE(RAND_bytes(wrapped.vchSalt.data(),wrapped.vchSalt.size())==1);
        ::wallet::CCrypter crypter;
        BOOST_REQUIRE(crypter.SetKeyFromPassphrase(passphrase,wrapped.vchSalt,
            wrapped.nDeriveIterations,wrapped.nDerivationMethod));
        ::wallet::CKeyingMaterial secret(wrapping.bytes.begin(),wrapping.bytes.end());
        BOOST_REQUIRE(crypter.Encrypt(secret,wrapped.vchCryptedKey));
        // Use the native serialization for the test-only outer wrapping
        // record. The encrypted hybrid envelope authenticates the recovered
        // key; successful CBC padding alone is never recovery evidence.
        auto db=::wallet::MakeSQLiteDatabase(source_dir,options,status,error);
        BOOST_REQUIRE(db && status==::wallet::DatabaseStatus::SUCCESS);
        auto batch=db->MakeBatch();
        BOOST_CHECK(!wallet_lab::Store(*batch,chain,commitment,wrapping.bytes,created->encrypted));
        BOOST_REQUIRE(batch->TxnBegin());
        BOOST_REQUIRE(batch->Write(wrap_record_key,wrapped,false));
        auto wrong_chain=chain;
        wrong_chain[0]^=1;
        BOOST_CHECK(!wallet_lab::Store(*batch,wrong_chain,commitment,wrapping.bytes,created->encrypted));
        BOOST_REQUIRE(wallet_lab::Store(*batch,chain,commitment,wrapping.bytes,created->encrypted));
        BOOST_CHECK(!wallet_lab::Store(*batch,chain,commitment,wrapping.bytes,created->encrypted));
        BOOST_REQUIRE(wallet_lab::Recover(*batch,chain,commitment,wrapping.bytes).has_value());
        BOOST_REQUIRE(batch->TxnCommit());
    }
    // Explicitly clear the original plaintext wrapping buffer; all subsequent
    // signing must use a key reconstructed from the reopened backup.
    OPENSSL_cleanse(wrapping.bytes.data(),wrapping.bytes.size());
    options.require_create=false;
    options.require_existing=true;
    const std::vector<std::uint8_t> original(created->encrypted.begin(),created->encrypted.end());
    auto db=::wallet::MakeSQLiteDatabase(source_dir,options,status,error);
    BOOST_REQUIRE(db && status==::wallet::DatabaseStatus::SUCCESS);
    {
        auto batch=db->MakeBatch();
        BOOST_REQUIRE(!batch->Write(record_key,wallet_lab::Record{1,created->encrypted},false));
        BOOST_REQUIRE(batch->Exists(wrap_record_key));
        BOOST_REQUIRE(batch->TxnBegin());
        auto modified=created->encrypted;
        modified.back()^=1;
        BOOST_REQUIRE(batch->Write(record_key,wallet_lab::Record{1,modified},true));
        BOOST_REQUIRE(batch->Write(aborted_key,modified,false));
        // Destruction of an uncommitted native batch must roll back.
    }
    db.reset();
    options.require_create=false;
    options.require_existing=true;
    BOOST_REQUIRE(fs::exists(::wallet::SQLiteDataFile(source_dir)));
    db=::wallet::MakeSQLiteDatabase(source_dir,options,status,error);
    BOOST_REQUIRE(db && status==::wallet::DatabaseStatus::SUCCESS);
    {
        auto batch=db->MakeBatch();
        const auto readback=wallet_lab::ReadEncrypted(*batch,chain,commitment);
        BOOST_REQUIRE(readback.has_value());
        BOOST_CHECK(readback->encrypted==created->encrypted);
        BOOST_CHECK(!batch->Exists(aborted_key));
    }
    const auto backup_path=::wallet::SQLiteDataFile(backup_dir);
    BOOST_REQUIRE(!fs::exists(backup_path));
    BOOST_REQUIRE(db->Backup(fs::PathToString(backup_path)));
    db.reset();
    BOOST_REQUIRE(fs::exists(backup_path));
    std::vector<std::uint8_t> restored_envelope;
    ::wallet::CMasterKey restored_wrap;
    {
        auto restored_db=::wallet::MakeSQLiteDatabase(backup_dir,options,status,error);
        BOOST_REQUIRE(restored_db && status==::wallet::DatabaseStatus::SUCCESS);
        auto batch=restored_db->MakeBatch();
        const auto restored_record=wallet_lab::ReadEncrypted(*batch,chain,commitment);
        BOOST_REQUIRE(restored_record.has_value());
        restored_envelope.assign(restored_record->encrypted.begin(),restored_record->encrypted.end());
        BOOST_REQUIRE(batch->Read(wrap_record_key,restored_wrap));
        BOOST_CHECK(!batch->Exists(aborted_key));
        BOOST_REQUIRE(restored_envelope==original);
    }
    // Check bounded known fixture parameters before invoking the legacy
    // crypter. Do not treat untrusted KDF metadata as safe work parameters.
    BOOST_REQUIRE_EQUAL(restored_wrap.nDerivationMethod,0U);
    BOOST_REQUIRE_EQUAL(restored_wrap.nDeriveIterations,::wallet::CMasterKey::DEFAULT_DERIVE_ITERATIONS);
    BOOST_REQUIRE_EQUAL(restored_wrap.vchSalt.size(),::wallet::WALLET_CRYPTO_SALT_SIZE);
    BOOST_REQUIRE(restored_wrap.vchOtherDerivationParameters.empty());
    BOOST_REQUIRE_EQUAL(restored_wrap.vchCryptedKey.size(),48U);
    auto recover_wrap=[&](const SecureString& password,const ::wallet::CMasterKey& record,
                          ::wallet::CKeyingMaterial& output) {
        ::wallet::CCrypter crypter;
        return crypter.SetKeyFromPassphrase(password,record.vchSalt,
            record.nDeriveIterations,record.nDerivationMethod) &&
            crypter.Decrypt(record.vchCryptedKey,output) && output.size()==32 &&
            profundus::wallet::recover_public(chain,commitment,output,restored_envelope).has_value();
    };
    {
        ::wallet::CKeyingMaterial wrong;
        BOOST_CHECK(!recover_wrap(wrong_passphrase,restored_wrap,wrong));
        auto damaged=restored_wrap;
        // Alter the first CBC ciphertext block (not padding-only bytes).
        damaged.vchCryptedKey[0]^=1;
        ::wallet::CKeyingMaterial tampered;
        BOOST_CHECK(!recover_wrap(passphrase,damaged,tampered));
    }
    ::wallet::CKeyingMaterial recovered;
    BOOST_REQUIRE(recover_wrap(passphrase,restored_wrap,recovered));
    BOOST_REQUIRE_EQUAL(recovered.size(),wrapping.bytes.size());
    std::copy(recovered.begin(),recovered.end(),wrapping.bytes.begin());
    const auto restored_pair=profundus::wallet::recover_public(chain,commitment,
        wrapping.bytes,restored_envelope);
    BOOST_REQUIRE(restored_pair.has_value());
    BOOST_CHECK(restored_pair->classical==created->public_pair.classical);
    BOOST_CHECK(restored_pair->post_quantum==created->public_pair.post_quantum);

    std::array<std::uint8_t,34> fixture{};
    fixture[0]=validation::FIXTURE_MARKER;fixture[1]=32;
    std::copy(commitment.begin(),commitment.end(),fixture.begin()+2);
    const CScript previous_script(fixture.begin(),fixture.end());
    const COutPoint outpoint(Txid::FromUint256(txid),0);
    CCoinsView base;
    CCoinsViewCache coins(&base);
    coins.AddCoin(outpoint,Coin{CTxOut{1000,previous_script},1,false},false);
    uint256 approved_tip=genesis;
    approved_tip.begin()[0]^=1;
    coins.SetBestBlock(approved_tip);
    CMutableTransaction mtx;
    mtx.version=2;mtx.nLockTime=0;
    mtx.vin.emplace_back(outpoint);
    mtx.vin[0].nSequence=1;
    const std::array<std::uint8_t,1> destination{0x51};
    mtx.vout.emplace_back(900,CScript(destination.begin(),destination.end()));
    const std::array prevouts{tx::Prevout{raw_txid,0,1000,fixture,1}};
    const std::array outputs{tx::Output{900,destination}};
    tx::Digest digest{},spending{};
    BOOST_REQUIRE(tx::transaction_commitment(chain,2,prevouts,outputs,0,digest)==tx::Result::ok);
    BOOST_REQUIRE(tx::spending_commitment(digest,0,1,spending)==tx::Result::ok);
    // The primary spend now signs directly from the reopened native record.
    auto restored_db=::wallet::MakeSQLiteDatabase(backup_dir,options,status,error);
    BOOST_REQUIRE(restored_db && status==::wallet::DatabaseStatus::SUCCESS);
    auto stored_witness=[&]() {
        auto batch=restored_db->MakeBatch();
        BOOST_CHECK(!wallet_lab::Sign(*batch,chain,commitment,spending,{}).has_value());
        auto wrong=wrapping.bytes;
        wrong[0]^=1;
        BOOST_CHECK(!wallet_lab::Sign(*batch,chain,commitment,spending,wrong).has_value());
        OPENSSL_cleanse(wrong.data(),wrong.size());
        auto other=commitment;
        other[0]^=1;
        BOOST_CHECK(!wallet_lab::ReadEncrypted(*batch,chain,other).has_value());
        BOOST_CHECK(!wallet_lab::Sign(*batch,chain,other,spending,wrapping.bytes).has_value());
        BOOST_REQUIRE(batch->TxnBegin());
        BOOST_REQUIRE(batch->Write(record_key,wallet_lab::Record{2,created->encrypted},true));
        BOOST_CHECK(!wallet_lab::ReadEncrypted(*batch,chain,commitment).has_value());
        BOOST_REQUIRE(batch->TxnAbort());
        BOOST_REQUIRE(batch->TxnBegin());
        // Raw serialized record with trailing data must not silently decode.
        // DatabaseBatch::Write serializes its value; DataStream itself is
        // not a serializable value. A pair writes the record then one byte
        // without adding a container length prefix.
        const auto extended=std::make_pair(wallet_lab::Record{1,created->encrypted},std::uint8_t{0});
        BOOST_REQUIRE(batch->Write(record_key,extended,true));
        BOOST_CHECK(!wallet_lab::ReadEncrypted(*batch,chain,commitment).has_value());
        BOOST_REQUIRE(batch->TxnAbort());
        BOOST_REQUIRE(batch->TxnBegin());
        auto damaged=created->encrypted;
        damaged.back()^=1;
        BOOST_REQUIRE(batch->Write(record_key,wallet_lab::Record{1,damaged},true));
        BOOST_CHECK(!wallet_lab::Recover(*batch,chain,commitment,wrapping.bytes).has_value());
        BOOST_CHECK(!wallet_lab::Sign(*batch,chain,commitment,spending,wrapping.bytes).has_value());
        BOOST_REQUIRE(batch->TxnAbort());
        BOOST_REQUIRE(wallet_lab::Recover(*batch,chain,commitment,wrapping.bytes).has_value());
        return wallet_lab::Sign(*batch,chain,commitment,spending,wrapping.bytes);
    };
    const auto witness=stored_witness();
    restored_db.reset();
    BOOST_REQUIRE(witness.has_value());
    // F3D-F3F: bind approval to a complete native transaction and the
    // authenticated coins view, not a digest supplied to the raw signer.
    const CTransaction unsigned_one(mtx);
    const auto preview=wallet_lab::PreviewSpend(unsigned_one,coins,genesis,2,commitment,
        validation::LabEncoding::synthetic);
    BOOST_REQUIRE(preview.has_value());
    BOOST_CHECK(preview->transaction_digest==digest);
    BOOST_CHECK(preview->tip==approved_tip);
    BOOST_CHECK_EQUAL(preview->fee,100);
    {
        auto db=::wallet::MakeSQLiteDatabase(backup_dir,options,status,error);
        BOOST_REQUIRE(db && status==::wallet::DatabaseStatus::SUCCESS);
        auto batch=db->MakeBatch();
        auto sign=[&](const CTransaction& item,const CCoinsViewCache& view,
                     const wallet_lab::SpendPreview& approval,CAmount cap,tx::Bytes key) {
            return wallet_lab::SignApprovedSpend(*batch,item,view,genesis,2,approval,cap,key);
        };
        BOOST_CHECK(!sign(unsigned_one,coins,*preview,99,wrapping.bytes));
        BOOST_CHECK(!sign(unsigned_one,coins,*preview,-1,wrapping.bytes));
        BOOST_CHECK(!sign(unsigned_one,coins,*preview,100,{}));
        auto wrong_key=wrapping.bytes;
        wrong_key[0]^=1;
        BOOST_CHECK(!sign(unsigned_one,coins,*preview,100,wrong_key));
        OPENSSL_cleanse(wrong_key.data(),wrong_key.size());
        auto altered=mtx;
        altered.vout[0].nValue--;
        BOOST_CHECK(!sign(CTransaction(altered),coins,*preview,1000,wrapping.bytes));
        altered=mtx;
        altered.vin[0].nSequence++;
        BOOST_CHECK(!sign(CTransaction(altered),coins,*preview,100,wrapping.bytes));
        altered=mtx;
        altered.vin[0].scriptWitness.stack.emplace_back(1,0);
        BOOST_CHECK(!sign(CTransaction(altered),coins,*preview,100,wrapping.bytes));
        altered=mtx;
        altered.vin.push_back(altered.vin.front());
        BOOST_CHECK(!wallet_lab::PreviewSpend(CTransaction(altered),coins,genesis,2,commitment,
            validation::LabEncoding::synthetic));
        auto wrong_approval=*preview;
        wrong_approval.chain[0]^=1;
        BOOST_CHECK(!sign(unsigned_one,coins,wrong_approval,100,wrapping.bytes));
        CCoinsViewCache stale(&coins);
        stale.SetBestBlock(genesis);
        BOOST_CHECK(!sign(unsigned_one,stale,*preview,100,wrapping.bytes));
        CCoinsViewCache missing(&coins);
        BOOST_REQUIRE(missing.SpendCoin(outpoint));
        BOOST_CHECK(!sign(unsigned_one,missing,*preview,100,wrapping.bytes));
        CCoinsViewCache changed_amount(&coins);
        BOOST_REQUIRE(changed_amount.SpendCoin(outpoint));
        changed_amount.AddCoin(outpoint,Coin{CTxOut{1001,previous_script},1,false},true);
        BOOST_CHECK(!sign(unsigned_one,changed_amount,*preview,1000,wrapping.bytes));
        const auto signed_tx=sign(unsigned_one,coins,*preview,100,wrapping.bytes);
        BOOST_REQUIRE(signed_tx.has_value());
        BOOST_CHECK(unsigned_one.vin[0].scriptWitness.IsNull());
        BOOST_CHECK(signed_tx->vin[0].scriptWitness.stack.size()==4);
        mtx=*signed_tx;
    }
    std::unique_ptr<secp256k1_context,decltype(&secp256k1_context_destroy)>
        ctx(secp256k1_context_create(SECP256K1_CONTEXT_NONE),secp256k1_context_destroy);
    pq::Provider provider;
    BOOST_REQUIRE(ctx && provider.ready());
    auto check=[&](bool active=true,validation::WorkBudget budget={0,5,5}){
        return core_adapter::CheckCandidate(CTransaction(mtx),coins,genesis,active,budget,ctx.get(),&provider).result;
    };
    BOOST_CHECK(check()==validation::Result::protected_inputs_valid);
    BOOST_CHECK(check(false)==validation::Result::inactive);
    using core_adapter::ClassifyCandidate;
    using D=core_adapter::CandidateDisposition;
    BOOST_CHECK(ClassifyCandidate(check())==D::continue_legacy);
    BOOST_CHECK(ClassifyCandidate(check(false))==D::defer_local);
    const auto unavailable=core_adapter::CheckCandidate(CTransaction(mtx),coins,genesis,
        true,{0,5,5},ctx.get(),nullptr);
    BOOST_CHECK(unavailable.result==validation::Result::local_error);
    BOOST_CHECK(ClassifyCandidate(unavailable.result)==D::defer_local);
    BOOST_CHECK(check(true,{0,5,4})==validation::Result::over_budget);

    // Extend the existing authenticated fixture: two protected prevouts
    // with distinct spending transcripts, exercising two real crypto jobs.
    uint256 txid2=txid;
    txid2.begin()[0]=10;
    tx::Digest raw_txid2{};
    std::copy(txid2.begin(),txid2.end(),raw_txid2.begin());
    const COutPoint outpoint2(Txid::FromUint256(txid2),0);
    coins.AddCoin(outpoint2,Coin{CTxOut{1000,previous_script},1,false},false);
    CMutableTransaction two=mtx;
    two.vin.emplace_back(outpoint2);
    two.vin[1].nSequence=2;
    two.vout[0].nValue=1900;
    const std::array two_prevouts{tx::Prevout{raw_txid,0,1000,fixture,1},
                                 tx::Prevout{raw_txid2,0,1000,fixture,2}};
    const std::array two_outputs{tx::Output{1900,destination}};
    tx::Digest two_digest{};
    BOOST_REQUIRE(tx::transaction_commitment(chain,2,two_prevouts,two_outputs,0,two_digest)==tx::Result::ok);
    // Two inputs are signed as one atomic return value. A later failure
    // never changes the original unsigned transaction.
    for(auto& input:two.vin) input.scriptWitness.stack.clear();
    const CTransaction unsigned_two(two);
    const auto approved_two=wallet_lab::PreviewSpend(unsigned_two,coins,genesis,2,commitment,
        validation::LabEncoding::synthetic);
    BOOST_REQUIRE(approved_two.has_value());
    BOOST_CHECK(approved_two->transaction_digest==two_digest);
    {
        auto db=::wallet::MakeSQLiteDatabase(backup_dir,options,status,error);
        BOOST_REQUIRE(db && status==::wallet::DatabaseStatus::SUCCESS);
        auto batch=db->MakeBatch();
#ifdef PROFUNDUS_TEST_QUEUED_IMPORT_FAULT
        {
            ImportFaultScope fault;
            BOOST_CHECK(!wallet_lab::SignApprovedSpend(*batch,unsigned_two,coins,genesis,2,
                *approved_two,100,wrapping.bytes));
        }
#endif
        BOOST_CHECK(unsigned_two.vin[0].scriptWitness.IsNull());
        BOOST_CHECK(unsigned_two.vin[1].scriptWitness.IsNull());
        const auto signed_two=wallet_lab::SignApprovedSpend(*batch,unsigned_two,coins,genesis,2,
            *approved_two,100,wrapping.bytes);
        BOOST_REQUIRE(signed_two.has_value());
        two=*signed_two;
    }
    using R=validation::Result;
    // Two distinct single-input spends for a block-scoped accounting
    // fixture; do not count the same prevout twice. Legacy input is
    // independent and is NOT approved by this candidate session.
    CMutableTransaction second=mtx;
    second.vin[0].prevout=outpoint2;
    const std::array second_prevouts{tx::Prevout{raw_txid2,0,1000,fixture,1}};
    tx::Digest second_digest{},second_spending{};
    BOOST_REQUIRE(tx::transaction_commitment(chain,2,second_prevouts,outputs,0,second_digest)==tx::Result::ok);
    BOOST_REQUIRE(tx::spending_commitment(second_digest,0,1,second_spending)==tx::Result::ok);
    const auto second_witness=profundus::wallet::sign_candidate(chain,commitment,second_spending,wrapping.bytes,restored_envelope);
    BOOST_REQUIRE(second_witness.has_value());
    const auto second_fields=tx::parse_witness(*second_witness);
    BOOST_REQUIRE(second_fields.has_value());
    second.vin[0].scriptWitness.stack.clear();
    for(const auto item:{second_fields->classical_key,second_fields->pq_key,second_fields->classical_signature,second_fields->pq_signature})
        second.vin[0].scriptWitness.stack.emplace_back(item.begin(),item.end());
    uint256 legacy_id=txid;
    legacy_id.begin()[0]=11;
    const COutPoint legacy_outpoint(Txid::FromUint256(legacy_id),0);
    coins.AddCoin(legacy_outpoint,Coin{CTxOut{1000,CScript(destination.begin(),destination.end())},1,false},false);
    CMutableTransaction legacy=mtx;
    legacy.vin[0].prevout=legacy_outpoint;
    legacy.vin[0].scriptWitness.stack.clear();
    // F2Q: chained candidate spends on a disposable child coins cache.
    // No legacy or whole-block validity is implied by these checks.
    auto sign_single=[&](CMutableTransaction& spend,const tx::Prevout& input,
                         const tx::Output& output) {
        const std::array ins{input};
        const std::array outs{output};
        tx::Digest transaction_digest{},input_digest{};
        BOOST_REQUIRE(tx::transaction_commitment(chain,spend.version,ins,outs,
            spend.nLockTime,transaction_digest)==tx::Result::ok);
        BOOST_REQUIRE(tx::spending_commitment(transaction_digest,0,1,input_digest)==tx::Result::ok);
        const auto signed_bytes=profundus::wallet::sign_candidate(chain,commitment,input_digest,
            wrapping.bytes,restored_envelope);
        BOOST_REQUIRE(signed_bytes.has_value());
        const auto fields=tx::parse_witness(*signed_bytes);
        BOOST_REQUIRE(fields.has_value());
        auto& stack=spend.vin[0].scriptWitness.stack;
        stack.clear();
        for(const auto item:{fields->classical_key,fields->pq_key,fields->classical_signature,fields->pq_signature})
            stack.emplace_back(item.begin(),item.end());
    };
    CMutableTransaction fund=mtx;
    fund.vout[0].scriptPubKey=previous_script;
    sign_single(fund,prevouts[0],tx::Output{900,fixture});
    const CTransaction fund_tx(fund);
    const COutPoint funded(fund_tx.GetHash(),0);
    tx::Digest funded_hash{};
    const auto fund_hash=fund_tx.GetHash().ToUint256();
    std::copy(fund_hash.begin(),fund_hash.end(),funded_hash.begin());
    CMutableTransaction chained=mtx;
    chained.vin[0].prevout=funded;
    chained.vout[0].nValue=800;
    sign_single(chained,tx::Prevout{funded_hash,0,900,fixture,1},tx::Output{800,destination});
    const CTransaction chained_tx(chained);
    const COutPoint final_out(chained_tx.GetHash(),0);
    for(const int workers:{0,3}) {
        core_adapter::CandidateQueue queue(2,workers);
        auto staged_attempt=[&](std::uint64_t limit,bool corrupt,bool inject) {
            CCoinsViewCache staged(&coins);
            core_adapter::CandidateBlockSession session(5,limit);
            const auto first=session.CheckNext(fund_tx,staged,genesis,true,nullptr,nullptr,&queue);
            BOOST_REQUIRE(first.result==R::protected_inputs_valid);
            BOOST_REQUIRE(staged.SpendCoin(outpoint));
            AddCoins(staged,fund_tx,2);
            BOOST_CHECK(!staged.HaveCoin(outpoint));
            BOOST_CHECK(staged.HaveCoin(funded));
            CMutableTransaction candidate=chained;
            if(corrupt) candidate.vin[0].scriptWitness.stack[3][0]^=1;
            validation::Outcome outcome{};
#ifdef PROFUNDUS_TEST_QUEUED_IMPORT_FAULT
            if(inject) {
                ImportFaultScope fault;
                outcome=session.CheckNext(CTransaction(candidate),staged,genesis,true,nullptr,nullptr,&queue);
                BOOST_CHECK_EQUAL(injected_pq_imports.load(),1U);
            } else
#endif
            {
                outcome=session.CheckNext(CTransaction(candidate),staged,genesis,true,nullptr,nullptr,&queue);
            }
            if(outcome.result==R::protected_inputs_valid) {
                BOOST_REQUIRE(staged.SpendCoin(funded));
                AddCoins(staged,chained_tx,2);
                BOOST_CHECK(!staged.HaveCoin(funded));
                BOOST_CHECK(staged.HaveCoin(final_out));
                BOOST_CHECK_EQUAL(session.Used(),10U);
                BOOST_CHECK(!session.Stopped());
            } else {
                BOOST_CHECK(session.Stopped());
                BOOST_CHECK(staged.HaveCoin(funded));
                BOOST_CHECK(!staged.HaveCoin(final_out));
            }
            // Never flush the disposable child view into the parent.
            (void)inject;
            return outcome.result;
        };
        BOOST_CHECK(staged_attempt(9,false,false)==R::over_budget);
        BOOST_CHECK(staged_attempt(10,true,false)==R::invalid_signature_or_key);
#ifdef PROFUNDUS_TEST_QUEUED_IMPORT_FAULT
        BOOST_CHECK(staged_attempt(10,false,true)==R::local_error);
#endif
        BOOST_CHECK(staged_attempt(10,false,false)==R::protected_inputs_valid);
        BOOST_CHECK(coins.HaveCoin(outpoint));
        BOOST_CHECK(!coins.HaveCoin(funded));
        BOOST_CHECK(!coins.HaveCoin(final_out));
    }
    for(const int workers:{0,3}) {
        core_adapter::CandidateQueue queue(2,workers);
        auto next=[&](core_adapter::CandidateBlockSession& session,const CMutableTransaction& input) {
            return session.CheckNext(CTransaction(input),coins,genesis,true,nullptr,nullptr,&queue);
        };
        core_adapter::CandidateBlockSession exact(5,10);
        BOOST_CHECK(next(exact,mtx).result==R::protected_inputs_valid);
        BOOST_CHECK_EQUAL(exact.Used(),5U);
        BOOST_CHECK(next(exact,legacy).result==R::no_protected_inputs);
        BOOST_CHECK_EQUAL(exact.Used(),5U);
        BOOST_CHECK(next(exact,second).result==R::protected_inputs_valid);
        BOOST_CHECK_EQUAL(exact.Used(),10U);
        BOOST_CHECK(!exact.Stopped());
        core_adapter::CandidateBlockSession short_budget(5,9);
        BOOST_CHECK(next(short_budget,mtx).result==R::protected_inputs_valid);
#ifdef PROFUNDUS_TEST_QUEUED_IMPORT_FAULT
        {
            ImportFaultScope fault;
            BOOST_CHECK(next(short_budget,second).result==R::over_budget);
            BOOST_CHECK_EQUAL(injected_pq_imports.load(),0U);
        }
#else
        BOOST_CHECK(next(short_budget,second).result==R::over_budget);
#endif
        BOOST_CHECK(short_budget.Stopped());
        BOOST_CHECK_EQUAL(short_budget.Used(),5U);
        BOOST_CHECK(next(short_budget,legacy).result==R::over_budget);
        core_adapter::CandidateBlockSession invalid_cost(0,10);
        BOOST_CHECK(next(invalid_cost,legacy).result==R::local_error);
        BOOST_CHECK(invalid_cost.Stopped());
        core_adapter::CandidateBlockSession rejected(5,10);
        second.vin[0].scriptWitness.stack[2][0]^=1;
        BOOST_CHECK(next(rejected,second).result==R::invalid_signature_or_key);
        second.vin[0].scriptWitness.stack[2][0]^=1;
        BOOST_CHECK(rejected.Stopped());
        BOOST_CHECK_EQUAL(rejected.Used(),5U);
        BOOST_CHECK(next(rejected,mtx).result==R::invalid_signature_or_key);
#ifdef PROFUNDUS_TEST_QUEUED_IMPORT_FAULT
        core_adapter::CandidateBlockSession deferred(5,10);
        BOOST_CHECK(next(deferred,mtx).result==R::protected_inputs_valid);
        {
            ImportFaultScope fault;
            BOOST_CHECK(next(deferred,second).result==R::local_error);
            BOOST_CHECK_EQUAL(injected_pq_imports.load(),1U);
        }
        BOOST_CHECK_EQUAL(deferred.Used(),10U);
        BOOST_CHECK(deferred.Stopped());
        BOOST_CHECK(next(deferred,legacy).result==R::local_error);
        // A fresh attempt after recovery starts at zero, not stale work.
        core_adapter::CandidateBlockSession retry(5,10);
        BOOST_CHECK_EQUAL(retry.Used(),0U);
        BOOST_CHECK(next(retry,mtx).result==R::protected_inputs_valid);
        BOOST_CHECK(next(retry,second).result==R::protected_inputs_valid);
        BOOST_CHECK_EQUAL(retry.Used(),10U);
#endif
    }
    for(const int workers:{0,3}) {
        core_adapter::CandidateQueue queue(2,workers);
        auto run=[&](validation::WorkBudget budget={0,5,10},bool queued=true,bool active=true) {
            return core_adapter::CheckCandidate(CTransaction(two),coins,genesis,active,budget,
                queued?nullptr:ctx.get(),queued?nullptr:&provider,queued?&queue:nullptr);
        };
        const auto valid=run();
        BOOST_CHECK(valid.result==R::protected_inputs_valid && valid.charged==10);
        const auto sync=run({0,5,10},false);
        BOOST_CHECK(sync.result==valid.result && sync.charged==valid.charged);

#ifdef PROFUNDUS_TEST_QUEUED_IMPORT_FAULT
        // Both genuine hybrid checks encounter the injected local import
        // failure. Check exact invocation count, budget and recovery.
        {
            ImportFaultScope fault;
            const auto result=run();
            BOOST_CHECK(result.result==R::local_error && result.charged==10);
            BOOST_CHECK_EQUAL(injected_pq_imports.load(),2U);
        }
        BOOST_CHECK(run().result==R::protected_inputs_valid);
        // A classical mismatch in one input and local provider failure in
        // the other: never collapse this to a peer-invalid candidate.
        for(unsigned i=0;i<2;++i) {
            two.vin[i].scriptWitness.stack[2][0]^=1;
            {
                ImportFaultScope fault;
                const auto result=run();
                BOOST_CHECK(result.result==R::local_error && result.charged==10);
                BOOST_CHECK_EQUAL(injected_pq_imports.load(),1U);
            }
            two.vin[i].scriptWitness.stack[2][0]^=1;
            BOOST_CHECK(run().result==R::protected_inputs_valid);
        }
        // Over-budget must reject before any provider import.
        {
            ImportFaultScope fault;
            const auto result=run({0,5,9});
            BOOST_CHECK(result.result==R::over_budget && result.charged==0);
            BOOST_CHECK_EQUAL(injected_pq_imports.load(),0U);
        }
#endif

        BOOST_CHECK(run({0,5,9}).result==R::over_budget);
        BOOST_CHECK(run({0,5,10},true,false).result==R::inactive);
        // Corrupt each classical signature independently, then restore.
        for(unsigned i=0;i<2;++i) {
            two.vin[i].scriptWitness.stack[2][0]^=1;
            BOOST_CHECK(run().result==R::invalid_signature_or_key);
            BOOST_CHECK(run({0,5,10},false).result==R::invalid_signature_or_key);
            two.vin[i].scriptWitness.stack[2][0]^=1;
            BOOST_CHECK(run().result==R::protected_inputs_valid);
        }
        // Wrong PQ signature also fails, without contaminating the queue.
        two.vin[1].scriptWitness.stack[3][0]^=1;
        BOOST_CHECK(run().result==R::invalid_signature_or_key);
        two.vin[1].scriptWitness.stack[3][0]^=1;
        BOOST_CHECK(run().result==R::protected_inputs_valid);
        two.vout[0].nValue--;
        BOOST_CHECK(run().result==R::invalid_signature_or_key);
        two.vout[0].nValue++;
        BOOST_CHECK(run().result==R::protected_inputs_valid);
    }

    // F2R: opt-in timing of the full existing two-input hybrid adapter.
    // Timings never participate in correctness or consensus.
    if(std::getenv("PROFUNDUS_RESOURCE_OBSERVE")) {
        using Clock=std::chrono::steady_clock;
        const CTransaction measured(two);
        for(const int mode:{-1,0,3}) {
            core_adapter::CandidateQueue queue(2,std::max(mode,0));
            std::vector<double> elapsed;
            elapsed.reserve(100);
            for(unsigned i=0;i<110;++i) {
                const auto start=Clock::now();
                const auto result=core_adapter::CheckCandidate(measured,coins,genesis,true,
                    {0,5,10},mode<0?ctx.get():nullptr,mode<0?&provider:nullptr,
                    mode<0?nullptr:&queue);
                const auto duration=std::chrono::duration<double,std::micro>(Clock::now()-start).count();
                BOOST_REQUIRE(result.result==R::protected_inputs_valid && result.charged==10);
                if(i>=10) elapsed.push_back(duration);
            }
            std::sort(elapsed.begin(),elapsed.end());
            std::cout<<"HYBRID_BENCH mode="<<mode<<" inputs=2 samples="<<elapsed.size()
                <<" median_us="<<elapsed[50]<<" p95_us="<<elapsed[94]
                <<" max_us="<<elapsed.back()<<'\n';
        }
        std::cout<<"HYBRID_BENCH COMPLETE (observational only)\n";
    }

    // Use real adapter results, not a synthetic Error() demonstration.
    // These tests exercise the isolated native transport only.
    auto transport=[&](validation::Result result,D expected) {
        TxValidationState tx_state;
        BlockValidationState block_state;
        BOOST_CHECK(core_adapter::TransportCandidate(result,tx_state)==expected);
        BOOST_CHECK(core_adapter::TransportCandidate(result,block_state)==expected);
        BOOST_CHECK(!tx_state.IsInvalid() && !block_state.IsInvalid());
        BOOST_CHECK(tx_state.GetResult()==TxValidationResult::TX_RESULT_UNSET);
        BOOST_CHECK(block_state.GetResult()==BlockValidationResult::BLOCK_RESULT_UNSET);
        BOOST_CHECK(tx_state.IsError()==(expected==D::defer_local));
        BOOST_CHECK(block_state.IsError()==(expected==D::defer_local));
    };
    transport(check(),D::continue_legacy);
    transport(unavailable.result,D::defer_local);
    transport(check(false),D::defer_local);
    transport(check(true,{0,5,4}),D::reject_candidate);
    transport(check(true,{0,0,5}),D::defer_local);
    transport(check(true,{6,5,5}),D::defer_local);
    const auto bad_legacy_budget=core_adapter::CheckCandidate(CTransaction(legacy),coins,genesis,
        true,{0,0,5},ctx.get(),&provider);
    transport(bad_legacy_budget.result,D::defer_local);
    {
        TxValidationState prior;
        prior.Invalid(TxValidationResult::TX_MISSING_INPUTS,"legacy-missing-input");
        BOOST_CHECK(core_adapter::TransportCandidate(unavailable.result,prior)==D::reject_candidate);
        BOOST_CHECK(prior.IsInvalid() && prior.GetResult()==TxValidationResult::TX_MISSING_INPUTS);
        BOOST_CHECK_EQUAL(prior.GetRejectReason(),"legacy-missing-input");
        BlockValidationState failed;
        failed.Error("existing-local-error");
        BOOST_CHECK(core_adapter::TransportCandidate(check(),failed)==D::defer_local);
        BOOST_CHECK(failed.IsError());
        BOOST_CHECK_EQUAL(failed.GetRejectReason(),"existing-local-error");
    }
    // Missing coin evidence must defer before entering any PQ verification.
    mtx.vin[0].prevout.n=1;
#ifdef PROFUNDUS_TEST_QUEUED_IMPORT_FAULT
    {
        ImportFaultScope fault;
        core_adapter::CandidateQueue queue(2,3);
        const auto missing=core_adapter::CheckCandidate(CTransaction(mtx),coins,genesis,true,
            {0,5,5},nullptr,nullptr,&queue);
        transport(missing.result,D::defer_local);
        BOOST_CHECK_EQUAL(missing.charged,0U);
        BOOST_CHECK_EQUAL(injected_pq_imports.load(),0U);
    }
#endif
    transport(check(),D::defer_local);
    mtx.vin[0].prevout=outpoint;
    transport(check(),D::continue_legacy);

    mtx.vout[0].nValue--;
    BOOST_CHECK(check()==validation::Result::invalid_signature_or_key);
    mtx.vout[0].nValue++;
    mtx.vin[0].scriptWitness.stack.pop_back();
    BOOST_CHECK(check()==validation::Result::malformed);
    transport(check(),D::reject_candidate);
    mtx.vin[0].prevout.n=1;
    BOOST_CHECK(check()==validation::Result::local_error);
    mtx.vin[0].prevout=outpoint;
    BOOST_REQUIRE(coins.SpendCoin(outpoint));
    transport(check(),D::defer_local);
}

BOOST_AUTO_TEST_CASE(candidate_queue_disposition_contract)
{
    using R=profundus::validation::Result;
    using D=profundus::core_adapter::CandidateDisposition;
    using profundus::core_adapter::ClassifyCandidate;
    using profundus::core_adapter::CombineCandidate;
    // Synthetic completed outcomes only; no live consensus, shared coins
    // view, cryptographic worker or peer state is accessed by these jobs.
    struct Check {
        R input;
        std::optional<D>* slot;
        std::optional<int> operator()() const noexcept {
            *slot=ClassifyCandidate(input);
            // Always drain bounded candidate jobs, rather than returning
            // a first-error sentinel that can hide a local failure.
            return std::nullopt;
        }
    };
    BOOST_CHECK(ClassifyCandidate(R::no_protected_inputs)==D::continue_legacy);
    BOOST_CHECK(ClassifyCandidate(R::protected_inputs_valid)==D::continue_legacy);
    BOOST_CHECK(ClassifyCandidate(R::inactive)==D::defer_local);
    BOOST_CHECK(ClassifyCandidate(R::malformed)==D::reject_candidate);
    BOOST_CHECK(ClassifyCandidate(R::invalid_signature_or_key)==D::reject_candidate);
    BOOST_CHECK(ClassifyCandidate(R::over_budget)==D::reject_candidate);
    BOOST_CHECK(ClassifyCandidate(R::local_error)==D::defer_local);
    BOOST_CHECK(ClassifyCandidate(static_cast<R>(255))==D::defer_local);
    BOOST_CHECK(CombineCandidate(static_cast<D>(255),D::continue_legacy)==D::defer_local);
    const std::array outcomes{R::no_protected_inputs,R::protected_inputs_valid,R::inactive,
        R::malformed,R::invalid_signature_or_key,R::over_budget,R::local_error};
    for (const int workers:{0,3}) {
        CCheckQueue<Check> queue(2,workers);
        // Every ordered pair, repeated with the same queue to detect stale
        // results. Independent slots are read only after Complete joins.
        for (const R a:outcomes) for (const R b:outcomes) {
            std::array<std::optional<D>,2> slots{};
            CCheckQueueControl<Check> control(queue);
            std::vector<Check> work{{a,&slots[0]},{b,&slots[1]}};
            control.Add(std::move(work));
            BOOST_REQUIRE(!control.Complete().has_value());
            BOOST_REQUIRE(slots[0].has_value() && slots[1].has_value());
            const auto combined=CombineCandidate(*slots[0],*slots[1]);
            BOOST_CHECK(combined==CombineCandidate(ClassifyCandidate(a),ClassifyCandidate(b)));
            BOOST_CHECK(combined==CombineCandidate(*slots[1],*slots[0]));
            const bool defer=a==R::local_error || b==R::local_error ||
                             a==R::inactive || b==R::inactive;
            const bool reject=ClassifyCandidate(a)==D::reject_candidate ||
                              ClassifyCandidate(b)==D::reject_candidate;
            BOOST_CHECK(combined==(defer?D::defer_local:reject?D::reject_candidate:D::continue_legacy));
            // Demonstrate the existing native Error channel. This does not
            // alter ConnectBlock, mempool, caching or peer punishment.
            if (combined==D::defer_local) {
                TxValidationState tx_state;
                BlockValidationState block_state;
                tx_state.Error("profundus-candidate-local-error");
                block_state.Error("profundus-candidate-local-error");
                BOOST_CHECK(tx_state.IsError() && !tx_state.IsInvalid());
                BOOST_CHECK(block_state.IsError() && !block_state.IsInvalid());
            }
        }
    }
}
BOOST_FIXTURE_TEST_CASE(regtest_block_dry_run, TestChain100Setup)
{
    using namespace profundus;
    using R=validation::Result;
    using D=core_adapter::CandidateDisposition;
    struct Secret {
        std::array<std::uint8_t,32> bytes{};
        ~Secret(){OPENSSL_cleanse(bytes.data(),bytes.size());}
    } secret;
    BOOST_REQUIRE(RAND_priv_bytes(secret.bytes.data(),32)==1);
    const auto genesis=m_node.chainman->GetConsensus().hashGenesisBlock;
    tx::Digest chain{};
    std::copy(genesis.begin(),genesis.end(),chain.begin());
    const auto pair=profundus::wallet::generate(chain,secret.bytes);
    BOOST_REQUIRE(pair.has_value());
    std::array<std::uint8_t,34> script_bytes{};
    script_bytes[0]=0x52; script_bytes[1]=32;
    std::copy(pair->public_pair.commitment.begin(),pair->public_pair.commitment.end(),script_bytes.begin()+2);
    const CScript program(script_bytes.begin(),script_bytes.end());
    const CScript destination{OP_TRUE};
    const auto cb=m_coinbase_txns.front();
    const CAmount value=cb->vout[0].nValue-2000;
    BOOST_REQUIRE(value>2000);
    auto funding=CreateValidTransaction({cb},{COutPoint(cb->GetHash(),0)},1,
        {coinbaseKey},{CTxOut{value,program},CTxOut{1000,destination}},std::nullopt,std::nullopt).first;
    const auto funded=CreateAndProcessBlock({funding},destination);
    auto& cs=m_node.chainman->ActiveChainstate();
    const CTransaction parent(funding);
    const COutPoint point(parent.GetHash(),0);
    {
        LOCK(cs_main);
        BOOST_REQUIRE(cs.m_chain.Tip()->GetBlockHash()==funded.GetHash());
        BOOST_REQUIRE(cs.CoinsTip().HaveCoin(point));
    }
    CMutableTransaction spend;
    spend.version=2;
    spend.vin.emplace_back(point);
    spend.vin[0].nSequence=1;
    spend.vout.emplace_back(value-1000,destination);
    tx::Digest raw{};
    const auto parent_hash=parent.GetHash().ToUint256();
    std::copy(parent_hash.begin(),parent_hash.end(),raw.begin());
    const std::array inputs{tx::Prevout{raw,0,static_cast<std::uint64_t>(value),script_bytes,1}};
    const std::array outputs{tx::Output{static_cast<std::uint64_t>(value-1000),
        tx::Bytes(destination.data(),destination.size())}};
    tx::Digest digest{},bound{};
    BOOST_REQUIRE(tx::transaction_commitment(chain,2,inputs,outputs,0,digest)==tx::Result::ok);
    BOOST_REQUIRE(tx::spending_commitment(digest,0,1,bound)==tx::Result::ok);
    const auto witness=profundus::wallet::sign_candidate(chain,pair->public_pair.commitment,
        bound,secret.bytes,pair->encrypted);
    BOOST_REQUIRE(witness.has_value());
    const auto parsed=tx::parse_witness(*witness);
    BOOST_REQUIRE(parsed.has_value());
    for(const auto item:{parsed->classical_key,parsed->pq_key,parsed->classical_signature,parsed->pq_signature})
        spend.vin[0].scriptWitness.stack.emplace_back(item.begin(),item.end());
    const auto valid_block=CreateBlock({spend},destination,cs);
    auto corrupt=spend;
    corrupt.vin[0].scriptWitness.stack[3][0]^=1;
    const auto invalid_block=CreateBlock({corrupt},destination,cs);
    core_adapter::CandidateQueue queue(2,3);
    auto dry_run=[&](const CBlock& block,std::uint64_t limit,bool inject,unsigned expected_checks=1) {
        core_adapter::CandidateBlockSession session(5,limit,validation::LabEncoding::regtest_v2);
        unsigned checked=0;
        RegtestDryRunCheck check=[&](const CTransaction& txn,const CCoinsViewCache& view,BlockValidationState& state) {
            ++checked;
            const auto result=session.CheckNext(txn,view,genesis,true,nullptr,nullptr,&queue);
            const auto disposition=core_adapter::TransportCandidate(result.result,state);
            if(disposition==D::reject_candidate)
                return state.Invalid(BlockValidationResult::BLOCK_CONSENSUS,"profundus-regtest-candidate-rejected");
            return disposition==D::continue_legacy;
        };
        LOCK(cs_main);
        BlockValidationState state;
#ifdef PROFUNDUS_TEST_QUEUED_IMPORT_FAULT
        if(inject) {
            ImportFaultScope fault;
            state=TestBlockValidity(cs,block,true,true,&check);
            BOOST_CHECK_EQUAL(injected_pq_imports.load(),1U);
        } else
#endif
        {
            state=TestBlockValidity(cs,block,true,true,&check);
        }
        (void)inject;
        BOOST_CHECK_EQUAL(checked,expected_checks);
        BOOST_CHECK(cs.m_chain.Tip()->GetBlockHash()==funded.GetHash());
        BOOST_CHECK(cs.CoinsTip().HaveCoin(COutPoint(parent.GetHash(),1)));
        BOOST_CHECK(cs.CoinsTip().HaveCoin(point));
        BOOST_CHECK(!cs.CoinsTip().HaveCoin(COutPoint(CTransaction(spend).GetHash(),0)));
        return state;
    };
    // Old rules accept unknown v2 witness. This is intentionally NOT
    // protection; only the explicit lab callback adds candidate checking.
    {
        LOCK(cs_main);
        BOOST_CHECK(TestBlockValidity(cs,invalid_block,true,true).IsValid());
    }
    BOOST_CHECK(dry_run(valid_block,5,false).IsValid());
    BOOST_CHECK(dry_run(invalid_block,5,false).IsInvalid());
    BOOST_CHECK(dry_run(valid_block,4,false).IsInvalid());
#ifdef PROFUNDUS_TEST_QUEUED_IMPORT_FAULT
    const auto deferred=dry_run(valid_block,5,true);
    BOOST_CHECK(deferred.IsError() && !deferred.IsInvalid());
#endif
    BOOST_CHECK(dry_run(valid_block,5,false).IsValid());

    // F2W: use the actual regtest view for ordinary and protected bounds.
    CMutableTransaction legacy;
    legacy.version=2;
    legacy.vin.emplace_back(COutPoint(parent.GetHash(),1));
    legacy.vout.emplace_back(900,destination);
    {
        LOCK(cs_main);
        auto large=legacy;
        large.vout.resize(tx::MAX_RECORDS+1,CTxOut{0,destination});
        auto outcome=core_adapter::CheckCandidate(CTransaction(large),cs.CoinsTip(),
            genesis,true,{0,5,10},nullptr,nullptr,&queue,validation::LabEncoding::regtest_v2);
        BOOST_CHECK(outcome.result==R::no_protected_inputs && outcome.charged==0);
        large.vin[0].prevout=point;
        outcome=core_adapter::CheckCandidate(CTransaction(large),cs.CoinsTip(),
            genesis,true,{0,5,10},nullptr,nullptr,&queue,validation::LabEncoding::regtest_v2);
        BOOST_CHECK(outcome.result==R::malformed && outcome.charged==0);
    }

    // F2X: dependent protected spends and a separate legacy transaction
    // in one actual native block dry run. The earlier output exists only
    // in the native staging view.
    auto sign_spend=[&](CMutableTransaction& item,const COutPoint& source,
                        CAmount amount,const CScript& target) {
        item.vin[0].prevout=source;
        item.vout[0].scriptPubKey=target;
        item.vout[0].nValue=amount-1000;
        tx::Digest id{},digest{},bound{};
        const auto hash=source.hash.ToUint256();
        std::copy(hash.begin(),hash.end(),id.begin());
        const std::array ins{tx::Prevout{id,source.n,static_cast<std::uint64_t>(amount),
                                         script_bytes,item.vin[0].nSequence}};
        const std::array outs{tx::Output{static_cast<std::uint64_t>(amount-1000),
                                        tx::Bytes(target.data(),target.size())}};
        BOOST_REQUIRE(tx::transaction_commitment(chain,item.version,ins,outs,item.nLockTime,digest)==tx::Result::ok);
        BOOST_REQUIRE(tx::spending_commitment(digest,0,1,bound)==tx::Result::ok);
        const auto bytes=profundus::wallet::sign_candidate(chain,pair->public_pair.commitment,
            bound,secret.bytes,pair->encrypted);
        BOOST_REQUIRE(bytes.has_value());
        const auto fields=tx::parse_witness(*bytes);
        BOOST_REQUIRE(fields.has_value());
        auto& stack=item.vin[0].scriptWitness.stack;
        stack.clear();
        for(const auto field:{fields->classical_key,fields->pq_key,fields->classical_signature,fields->pq_signature})
            stack.emplace_back(field.begin(),field.end());
    };
    auto first=spend;
    sign_spend(first,point,value,program);
    const COutPoint middle(CTransaction(first).GetHash(),0);
    auto second=spend;
    sign_spend(second,middle,value-1000,destination);
    const COutPoint final_output(CTransaction(second).GetHash(),0);
    const auto mixed=CreateBlock({first,legacy,second},destination,cs);
    BOOST_CHECK(dry_run(mixed,10,false,3).IsValid());
    BOOST_CHECK(dry_run(mixed,9,false,3).IsInvalid());
    auto second_bad=second;
    second_bad.vin[0].scriptWitness.stack[2][0]^=1;
    const auto bad_hybrid=CreateBlock({first,legacy,second_bad},destination,cs);
    BOOST_CHECK(dry_run(bad_hybrid,10,false,3).IsInvalid());

    // F2Y: prove that candidate success does not bypass ordinary legacy
    // script checks. The callback itself returns success for this legacy
    // spend; native script verification must still reject it.
    auto bad_legacy=legacy;
    bad_legacy.vin[0].scriptSig=CScript{OP_RETURN};
    const auto bad_mixed=CreateBlock({first,bad_legacy},destination,cs);
    const auto legacy_failure=dry_run(bad_mixed,10,false,2);
    BOOST_CHECK(legacy_failure.IsInvalid());
    BOOST_CHECK_NE(legacy_failure.GetRejectReason(),"profundus-regtest-candidate-rejected");
    {
        LOCK(cs_main);
        BOOST_CHECK(cs.CoinsTip().HaveCoin(point));
        BOOST_CHECK(!cs.CoinsTip().HaveCoin(middle));
        BOOST_CHECK(!cs.CoinsTip().HaveCoin(final_output));
        RegtestDryRunCheck incomplete=[](const CTransaction&,const CCoinsViewCache&,BlockValidationState&) {
            return false;
        };
        const auto missing=TestBlockValidity(cs,valid_block,true,true,&incomplete);
        BOOST_CHECK(missing.IsError() && !missing.IsInvalid());
        BOOST_CHECK_EQUAL(missing.GetRejectReason(),"profundus-dry-run-incomplete");
        RegtestDryRunCheck throwing=[](const CTransaction&,const CCoinsViewCache&,BlockValidationState&)->bool {
            throw std::runtime_error("fixture callback failure");
        };
        const auto fault=TestBlockValidity(cs,valid_block,true,true,&throwing);
        BOOST_CHECK(fault.IsError() && !fault.IsInvalid());
        BOOST_CHECK_EQUAL(fault.GetRejectReason(),"profundus-dry-run-local-error");
    }
    BOOST_CHECK(dry_run(mixed,10,false,3).IsValid());
}

// A separate actual chain-connection check, not another dry run. The
// fixture opts in before genesis and cannot be selected through daemon/RPC.
struct ProfundusConnectedSetup : TestChain100Setup {
    ProfundusConnectedSetup()
        : TestChain100Setup(ChainType::REGTEST,
                            TestOpts{.extra_args={"-acceptnonstdtxn=1"},.profundus_regtest_enforcement=true}) {}
};

static UniValue ShieldStatus(node::NodeContext& node)
{
    JSONRPCRequest request;
    request.context=&node;
    request.strMethod="getquantumshieldinfo";
    request.params=UniValue(UniValue::VARR);
    if(RPCIsInWarmup(nullptr)) SetRPCWarmupFinished();
    return tableRPC.execute(request);
}
static void CheckInactiveProduction(const UniValue& status)
{
    BOOST_CHECK_EQUAL(status["schema_version"].getInt<int>(),1);
    BOOST_CHECK_EQUAL(status["status"].get_str(),"not_integrated");
    BOOST_CHECK_EQUAL(status["activation_status"].get_str(),"not_configured");
    BOOST_CHECK(status["candidate_native_paths_built"].get_bool());
    BOOST_CHECK(status["candidate_wallet_built"].get_bool());
    BOOST_CHECK(!status["consensus_integrated"].get_bool());
    BOOST_CHECK(!status["protected_receiving_enabled"].get_bool());
    BOOST_CHECK(!status["protected_spending_enabled"].get_bool());
    BOOST_CHECK(!status["legacy_outputs_protected"].get_bool());
}
BOOST_FIXTURE_TEST_CASE(regtest_ordinary_shield_status, TestingSetup)
{
    const auto status=ShieldStatus(m_node);
    CheckInactiveProduction(status);
    BOOST_CHECK(!status["fixture_enforcement_enabled"].get_bool());
}
BOOST_FIXTURE_TEST_CASE(regtest_connected_candidate, ProfundusConnectedSetup)
{
    using namespace profundus;
    auto& manager=*m_node.chainman;
    auto& cs=manager.ActiveChainstate();
    // A detached real descriptor CWallet plus a separate laboratory
    // sidecar. Both must survive backup and reopening independently.
    ::wallet::WalletContext context;
    context.args=&m_args;
    m_args.ForceSetArg("-keypool","2");
    const auto wallet_dir=m_path_root/"profundus-native-wallet";
    const auto sidecar_dir=m_path_root/"profundus-native-sidecar";
    const auto restored_wallet=m_path_root/"profundus-restored-wallet";
    const auto restored_sidecar=m_path_root/"profundus-restored-sidecar";
    const auto damaged_sidecar=m_path_root/"profundus-damaged-sidecar";
    const auto funded_wallet=m_path_root/"profundus-funded-wallet";
    const auto funded_sidecar=m_path_root/"profundus-funded-sidecar";
    const auto unrelated_wallet=m_path_root/"profundus-unrelated-wallet";
    for(const auto& dir:{wallet_dir,sidecar_dir,restored_wallet,restored_sidecar,damaged_sidecar,
                         funded_wallet,funded_sidecar,unrelated_wallet})
        BOOST_REQUIRE(fs::create_directory(dir));
    ::wallet::DatabaseOptions db_options;
    db_options.require_format=::wallet::DatabaseFormat::SQLITE;
    db_options.require_create=true;
    db_options.use_unsafe_sync=false;
    ::wallet::DatabaseStatus status{};
    bilingual_str error;
    std::vector<bilingual_str> warnings;
    auto open=[&](const fs::path& dir) {
        auto db=::wallet::MakeSQLiteDatabase(dir,db_options,status,error);
        BOOST_REQUIRE(db && status==::wallet::DatabaseStatus::SUCCESS);
        return db;
    };
    auto owner=::wallet::CWallet::CreateNew(context,"profundus-native-fixture",open(wallet_dir),
        ::wallet::WALLET_FLAG_DESCRIPTORS,error,warnings);
    BOOST_REQUIRE(owner);
    auto sidecar=open(sidecar_dir);
    BOOST_CHECK(!wallet_lab::CreateWalletRecord(manager,*owner,*sidecar));
    const SecureString passphrase{"disposable native wallet passphrase"};
    const SecureString wrong_passphrase{"wrong native wallet passphrase"};
    BOOST_REQUIRE(owner->EncryptWallet(passphrase));
    BOOST_CHECK(owner->IsLocked());
    BOOST_CHECK(!wallet_lab::CreateWalletRecord(manager,*owner,*sidecar));
    BOOST_REQUIRE(owner->Unlock(passphrase));
    BOOST_CHECK(!wallet_lab::CreateWalletRecord(manager,*owner,owner->GetDatabase()));
    const auto pair=wallet_lab::CreateWalletRecord(manager,*owner,*sidecar);
    BOOST_REQUIRE(pair.has_value());
    BOOST_REQUIRE(owner->Lock());
    BOOST_REQUIRE(owner->GetDatabase().Backup(fs::PathToString(::wallet::SQLiteDataFile(restored_wallet))));
    BOOST_REQUIRE(sidecar->Backup(fs::PathToString(::wallet::SQLiteDataFile(restored_sidecar))));
    BOOST_REQUIRE(sidecar->Backup(fs::PathToString(::wallet::SQLiteDataFile(damaged_sidecar))));
    owner.reset();
    sidecar.reset();
    db_options.require_create=false;
    db_options.require_existing=true;
    owner=::wallet::CWallet::LoadExisting(context,"profundus-restored-fixture",open(restored_wallet),error,warnings);
    BOOST_REQUIRE(owner);
    sidecar=open(restored_sidecar);
    BOOST_CHECK(owner->IsLocked());
    BOOST_CHECK(!owner->Unlock(wrong_passphrase));
    std::array<std::uint8_t,34> program_bytes{};
    program_bytes[0]=0x52; program_bytes[1]=32;
    std::copy(pair->commitment.begin(),pair->commitment.end(),program_bytes.begin()+2);
    const CScript program(program_bytes.begin(),program_bytes.end());
    const auto pubkey=coinbaseKey.GetPubKey();
    const CScript destination=CScript{} << std::vector<unsigned char>(pubkey.begin(),pubkey.end()) << OP_CHECKSIG;
    BOOST_REQUIRE(owner->Unlock(passphrase));
    const auto legacy_dest=owner->GetNewDestination(OutputType::BECH32,"disposable migration source");
    BOOST_REQUIRE(legacy_dest);
    const auto legacy_script=GetScriptForDestination(*legacy_dest);
    const auto cb=m_coinbase_txns.front();
    const CAmount legacy_value=cb->vout[0].nValue-2000;
    const CAmount value=legacy_value-100000;
    BOOST_REQUIRE(value>100000);
    const auto funding=CreateValidTransaction({cb},{COutPoint(cb->GetHash(),0)},1,
        {coinbaseKey},{CTxOut{legacy_value,legacy_script}},std::nullopt,std::nullopt).first;
    CreateAndProcessBlock({funding},destination);
    const COutPoint legacy_point(CTransaction(funding).GetHash(),0);
    CMutableTransaction migration;
    migration.version=2;
    migration.vin.emplace_back(legacy_point);
    migration.vout.emplace_back(value,program);
    const CTransaction unsigned_migration(migration);
    const auto migration_approval=wallet_lab::PreviewMigration(manager,*owner,*sidecar,unsigned_migration,pair->commitment);
    BOOST_REQUIRE(migration_approval);
    BOOST_CHECK_EQUAL(migration_approval->input_value,legacy_value);
    BOOST_CHECK_EQUAL(migration_approval->protected_value,value);
    BOOST_CHECK_EQUAL(migration_approval->fee,100000);
    BOOST_CHECK(!wallet_lab::SignMigration(manager,*owner,*sidecar,unsigned_migration,*migration_approval,99999));
    auto redirected=migration;
    redirected.vout[0].scriptPubKey=destination;
    BOOST_CHECK(!wallet_lab::SignMigration(manager,*owner,*sidecar,CTransaction(redirected),*migration_approval,100000));
    BOOST_REQUIRE(owner->Lock());
    BOOST_CHECK(!wallet_lab::SignMigration(manager,*owner,*sidecar,unsigned_migration,*migration_approval,100000));
    BOOST_REQUIRE(owner->Unlock(passphrase));
    const auto signed_migration=wallet_lab::SignMigration(manager,*owner,*sidecar,unsigned_migration,*migration_approval,100000);
    BOOST_REQUIRE(signed_migration);
    const auto migration_tx=MakeTransactionRef(*signed_migration);
    const COutPoint point(migration_tx->GetHash(),0);
    {
        LOCK(cs_main);
        BOOST_CHECK(cs.CoinsTip().HaveCoin(legacy_point));
        BOOST_CHECK(!cs.CoinsTip().HaveCoin(point));
        BOOST_CHECK(!m_node.mempool->exists(migration_tx->GetHash()));
        const auto accepted=manager.ProcessTransaction(migration_tx,false);
        BOOST_REQUIRE_MESSAGE(accepted.m_result_type==MempoolAcceptResult::ResultType::VALID,accepted.m_state.ToString());
    }
    auto snapshot=wallet_lab::InspectProtected(manager,*owner,*sidecar,pair->commitment,{point});
    BOOST_REQUIRE(snapshot);
    BOOST_CHECK_EQUAL(snapshot->available_verified,0);
    BOOST_CHECK_EQUAL(snapshot->pending_incoming,value);
    BOOST_CHECK(!wallet_lab::PreviewMigration(manager,*owner,*sidecar,unsigned_migration,pair->commitment));
    const auto funded=CreateAndProcessBlock({*signed_migration},destination);
    {
        const auto status=ShieldStatus(m_node);
        CheckInactiveProduction(status);
        BOOST_CHECK(status["fixture_enforcement_enabled"].get_bool());
        BOOST_CHECK_EQUAL(status["chain"].get_str(),"regtest");
        BOOST_CHECK_EQUAL(status["bestblockhash"].get_str(),funded.GetHash().GetHex());
    }
    snapshot=wallet_lab::InspectProtected(manager,*owner,*sidecar,pair->commitment,{point,legacy_point});
    BOOST_REQUIRE(snapshot);
    BOOST_CHECK_EQUAL(snapshot->available_verified,value);
    BOOST_CHECK_EQUAL(snapshot->pending_incoming,0);
    BOOST_CHECK_EQUAL(snapshot->absent_or_unrelated,1U);
    BOOST_CHECK(!wallet_lab::InspectProtected(manager,*owner,*sidecar,pair->commitment,{point,point}));
    // F4E2: a funded backup must preserve the same protected ownership
    // after closing both databases. No in-memory wallet state is reused.
    BOOST_REQUIRE(owner->Lock());
    BOOST_REQUIRE(owner->GetDatabase().Backup(fs::PathToString(::wallet::SQLiteDataFile(funded_wallet))));
    BOOST_REQUIRE(sidecar->Backup(fs::PathToString(::wallet::SQLiteDataFile(funded_sidecar))));
    owner.reset();
    sidecar.reset();
    owner=::wallet::CWallet::LoadExisting(context,"profundus-funded-restore",open(funded_wallet),error,warnings);
    BOOST_REQUIRE(owner);
    sidecar=open(funded_sidecar);
    BOOST_CHECK(owner->IsLocked());
    snapshot=wallet_lab::InspectProtected(manager,*owner,*sidecar,pair->commitment,{point,legacy_point});
    BOOST_REQUIRE(snapshot);
    BOOST_CHECK_EQUAL(snapshot->confirmed_unverified,value);
    BOOST_CHECK_EQUAL(snapshot->available_verified,0);
    BOOST_CHECK(!owner->Unlock(wrong_passphrase));
    BOOST_REQUIRE(owner->Unlock(passphrase));
    snapshot=wallet_lab::InspectProtected(manager,*owner,*sidecar,pair->commitment,{point,legacy_point});
    BOOST_REQUIRE(snapshot);
    BOOST_CHECK_EQUAL(snapshot->available_verified,value);
    BOOST_CHECK_EQUAL(snapshot->confirmed_unverified,0);
    BOOST_CHECK_EQUAL(snapshot->absent_or_unrelated,1U);
    BOOST_CHECK(snapshot->tip==funded.GetHash());
    // An independently encrypted wallet with the same passphrase must
    // never authenticate a different wallet's sidecar.
    {
        db_options.require_create=true;
        db_options.require_existing=false;
        auto unrelated=::wallet::CWallet::CreateNew(context,"profundus-unrelated",open(unrelated_wallet),
            ::wallet::WALLET_FLAG_DESCRIPTORS,error,warnings);
        db_options.require_create=false;
        db_options.require_existing=true;
        BOOST_REQUIRE(unrelated);
        BOOST_REQUIRE(unrelated->EncryptWallet(passphrase));
        BOOST_REQUIRE(unrelated->Unlock(passphrase));
        const auto mismatch=wallet_lab::InspectProtected(manager,*unrelated,*sidecar,pair->commitment,{point});
        BOOST_REQUIRE(mismatch);
        BOOST_CHECK_EQUAL(mismatch->confirmed_unverified,value);
        BOOST_CHECK_EQUAL(mismatch->available_verified,0);
        BOOST_REQUIRE(unrelated->Lock());
    }
    BOOST_REQUIRE(owner->Lock());
    snapshot=wallet_lab::InspectProtected(manager,*owner,*sidecar,pair->commitment,{point});
    BOOST_REQUIRE(snapshot);
    BOOST_CHECK_EQUAL(snapshot->confirmed_unverified,value);
    BOOST_CHECK_EQUAL(snapshot->available_verified,0);
    CMutableTransaction spend;
    spend.version=2;
    spend.vin.emplace_back(point);
    spend.vin[0].nSequence=1;
    spend.vout.emplace_back(value-100000,destination);
    const CTransaction unsigned_spend(spend);
    BOOST_CHECK(!wallet_lab::PreviewWalletSpend(manager,*owner,*sidecar,unsigned_spend,pair->commitment));
    BOOST_REQUIRE(owner->Unlock(passphrase));
    const auto approved=wallet_lab::PreviewWalletSpend(manager,*owner,*sidecar,unsigned_spend,pair->commitment);
    BOOST_REQUIRE(approved.has_value());
    BOOST_CHECK_EQUAL(approved->fee,100000);
    // F4E1: deliberately damage only a disposable backup. A confirmed
    // output must remain observed but never spendable without its envelope.
    {
        auto damaged=open(damaged_sidecar);
        BOOST_CHECK(wallet_lab::PreviewWalletSpend(manager,*owner,*damaged,unsigned_spend,pair->commitment));
        tx::Digest chain{};
        const auto& genesis=manager.GetConsensus().hashGenesisBlock;
        std::copy(genesis.begin(),genesis.end(),chain.begin());
        {
            auto batch=damaged->MakeBatch();
            BOOST_REQUIRE(batch->TxnBegin());
            BOOST_REQUIRE(batch->Erase(wallet_lab::Key(chain,pair->commitment)));
            BOOST_REQUIRE(batch->TxnCommit());
        }
        const auto unavailable=wallet_lab::InspectProtected(manager,*owner,*damaged,pair->commitment,{point});
        BOOST_REQUIRE(unavailable);
        BOOST_CHECK_EQUAL(unavailable->confirmed_unverified,value);
        BOOST_CHECK_EQUAL(unavailable->available_verified,0);
        BOOST_CHECK(!wallet_lab::PreviewWalletSpend(manager,*owner,*damaged,unsigned_spend,pair->commitment));
        BOOST_CHECK(!wallet_lab::SignWalletSpend(manager,*owner,*damaged,unsigned_spend,*approved,100000));
        BOOST_CHECK(unsigned_spend.vin[0].scriptWitness.IsNull());
        // The untouched matched backup still recovers the original record.
        const auto recovered=wallet_lab::PreviewWalletSpend(manager,*owner,*sidecar,unsigned_spend,pair->commitment);
        BOOST_REQUIRE(recovered);
        BOOST_CHECK(*recovered==*approved);
    }
    // Native passphrase rotation rewraps the same wallet master key.
    // The matched protected record must remain recoverable, without a
    // second sidecar encryption format or plaintext export.
    const SecureString rotated_passphrase{"rotated disposable fixture passphrase"};
    BOOST_REQUIRE(owner->Lock());
    BOOST_REQUIRE(owner->ChangeWalletPassphrase(passphrase,rotated_passphrase));
    BOOST_CHECK(!owner->Unlock(passphrase));
    BOOST_REQUIRE(owner->Unlock(rotated_passphrase));
    const auto rotated_preview=wallet_lab::PreviewWalletSpend(manager,*owner,*sidecar,unsigned_spend,pair->commitment);
    BOOST_REQUIRE(rotated_preview);
    BOOST_CHECK(*rotated_preview==*approved);
    BOOST_REQUIRE(owner->Lock());
    BOOST_REQUIRE(owner->ChangeWalletPassphrase(rotated_passphrase,passphrase));
    BOOST_CHECK(!owner->Unlock(rotated_passphrase));
    BOOST_REQUIRE(owner->Unlock(passphrase));
    BOOST_CHECK(!wallet_lab::SignWalletSpend(manager,*owner,*sidecar,unsigned_spend,*approved,99999));
    BOOST_REQUIRE(owner->Lock());
    BOOST_CHECK(!wallet_lab::SignWalletSpend(manager,*owner,*sidecar,unsigned_spend,*approved,100000));
    BOOST_REQUIRE(owner->Unlock(passphrase));
    const auto signed_spend=wallet_lab::SignWalletSpend(manager,*owner,*sidecar,unsigned_spend,*approved,100000);
    BOOST_REQUIRE(signed_spend.has_value());
    BOOST_CHECK(unsigned_spend.vin[0].scriptWitness.IsNull());
    spend=*signed_spend;
    BOOST_REQUIRE(owner->Lock());
    auto corrupt=spend;
    corrupt.vin[0].scriptWitness.stack[3][0]^=1;
    const auto invalid=std::make_shared<const CBlock>(CreateBlock({corrupt},destination,cs));
    const auto valid=std::make_shared<const CBlock>(CreateBlock({spend},destination,cs));
    BOOST_REQUIRE(invalid->GetHash()!=valid->GetHash());
    const COutPoint output(CTransaction(spend).GetHash(),0);
    auto unchanged=[&] {
        LOCK(cs_main);
        BOOST_CHECK(cs.m_chain.Tip()->GetBlockHash()==funded.GetHash());
        BOOST_CHECK(cs.CoinsTip().HaveCoin(point));
        BOOST_CHECK(!cs.CoinsTip().HaveCoin(output));
    };
    unchanged();
    const auto valid_tx=MakeTransactionRef(spend);
    const auto invalid_tx=MakeTransactionRef(corrupt);
    {
        LOCK(cs_main);
        const auto rejected=manager.ProcessTransaction(invalid_tx,false);
        BOOST_CHECK(rejected.m_state.IsInvalid());
        BOOST_CHECK_EQUAL(rejected.m_state.GetRejectReason(),"profundus-regtest-protected-rejected");
        BOOST_CHECK(!m_node.mempool->exists(valid_tx->GetHash()));
#ifdef PROFUNDUS_TEST_QUEUED_IMPORT_FAULT
        {
            ImportFaultScope fault;
            const auto deferred=manager.ProcessTransaction(valid_tx,false);
            BOOST_CHECK(deferred.m_state.IsError());
            BOOST_CHECK_EQUAL(injected_pq_imports.load(),1U);
            BOOST_CHECK(!m_node.mempool->exists(valid_tx->GetHash()));
        }
#endif
        const auto preview=manager.ProcessTransaction(valid_tx,true);
        BOOST_CHECK(preview.m_result_type==MempoolAcceptResult::ResultType::VALID);
        BOOST_CHECK(!m_node.mempool->exists(valid_tx->GetHash()));
        const auto accepted=manager.ProcessTransaction(valid_tx,false);
        BOOST_REQUIRE_MESSAGE(accepted.m_result_type==MempoolAcceptResult::ResultType::VALID,
                              accepted.m_state.ToString());
        BOOST_CHECK(m_node.mempool->exists(valid_tx->GetWitnessHash()));
    }
    BOOST_REQUIRE(owner->Unlock(passphrase));
    snapshot=wallet_lab::InspectProtected(manager,*owner,*sidecar,pair->commitment,{point});
    BOOST_REQUIRE(snapshot);
    BOOST_CHECK_EQUAL(snapshot->confirmed_reserved,value);
    BOOST_CHECK_EQUAL(snapshot->available_verified,0);
    BOOST_REQUIRE(owner->Lock());
    node::BlockAssembler::Options options;
    options.coinbase_output_script=destination;
    options.include_dummy_extranonce=true;
    const auto mined_template=node::BlockAssembler(cs,m_node.mempool.get(),options).CreateNewBlock();
    BOOST_REQUIRE(mined_template);
    BOOST_REQUIRE_EQUAL(mined_template->block.vtx.size(),2U);
    BOOST_CHECK(mined_template->block.vtx[1]->GetWitnessHash()==valid_tx->GetWitnessHash());
    // A local provider fault must prevent issuing a protected template,
    // even if the caller tries to disable ordinary template validation.
#ifdef PROFUNDUS_TEST_QUEUED_IMPORT_FAULT
    {
        ImportFaultScope fault;
        options.test_block_validity=false;
        BOOST_CHECK_THROW(node::BlockAssembler(cs,m_node.mempool.get(),options).CreateNewBlock(),std::runtime_error);
        BOOST_CHECK_EQUAL(injected_pq_imports.load(),1U);
    }
#endif
    // ProcessNewBlock's boolean reports processing success, not consensus
    // acceptance. Verify the actual index and UTXOs instead.
    (void)manager.ProcessNewBlock(invalid,true,true,nullptr);
    unchanged();
    {
        LOCK(cs_main);
        const auto* index=manager.m_blockman.LookupBlockIndex(invalid->GetHash());
        BOOST_REQUIRE(index);
        BOOST_CHECK((index->nStatus & BLOCK_FAILED_VALID)!=0);
    }
#ifdef PROFUNDUS_TEST_QUEUED_IMPORT_FAULT
    {
        ImportFaultScope fault;
        BOOST_CHECK(!manager.ProcessNewBlock(valid,true,true,nullptr));
        BOOST_CHECK_EQUAL(injected_pq_imports.load(),1U);
    }
    unchanged();
    {
        LOCK(cs_main);
        const auto* index=manager.m_blockman.LookupBlockIndex(valid->GetHash());
        BOOST_REQUIRE(index);
        BOOST_CHECK((index->nStatus & BLOCK_FAILED_VALID)==0);
    }
#endif
    // Retry the same stored block, not an easier replacement.
    BOOST_REQUIRE(manager.ProcessNewBlock(valid,true,true,nullptr));
    {
        LOCK(cs_main);
        BOOST_REQUIRE(cs.m_chain.Tip()->GetBlockHash()==valid->GetHash());
        BOOST_CHECK(!cs.CoinsTip().HaveCoin(point));
        BOOST_CHECK(cs.CoinsTip().HaveCoin(output));
        BOOST_CHECK(!m_node.mempool->exists(valid_tx->GetHash()));
        const auto* index=manager.m_blockman.LookupBlockIndex(valid->GetHash());
        BOOST_REQUIRE(index);
        BOOST_CHECK(index->IsValid(BLOCK_VALID_SCRIPTS));
        BOOST_CHECK((index->nStatus & BLOCK_FAILED_VALID)==0);
    }
    BOOST_REQUIRE(owner->Unlock(passphrase));
    snapshot=wallet_lab::InspectProtected(manager,*owner,*sidecar,pair->commitment,{point,output});
    BOOST_REQUIRE(snapshot);
    BOOST_CHECK_EQUAL(snapshot->available_verified,0);
    BOOST_CHECK_EQUAL(snapshot->confirmed_reserved,0);
    BOOST_CHECK_EQUAL(snapshot->absent_or_unrelated,2U);
    // Exercise native disconnect/reconsider, not synthetic coins edits.
    // Reorg admission may restore a valid transaction to the mempool.
    CBlockIndex* disconnected;
    {
        LOCK(cs_main);
        disconnected=manager.m_blockman.LookupBlockIndex(valid->GetHash());
        BOOST_REQUIRE(disconnected);
    }
    BlockValidationState reorg_state;
    BOOST_REQUIRE(cs.InvalidateBlock(reorg_state,disconnected));
    BOOST_REQUIRE(cs.ActivateBestChain(reorg_state));
    BOOST_REQUIRE(reorg_state.IsValid());
    unchanged();
    snapshot=wallet_lab::InspectProtected(manager,*owner,*sidecar,pair->commitment,{point,output});
    BOOST_REQUIRE(snapshot);
    BOOST_CHECK_EQUAL(snapshot->available_verified,0);
    BOOST_CHECK_EQUAL(snapshot->confirmed_reserved,value);
    BOOST_CHECK(!wallet_lab::PreviewWalletSpend(manager,*owner,*sidecar,unsigned_spend,pair->commitment));
    BOOST_CHECK(!wallet_lab::SignWalletSpend(manager,*owner,*sidecar,unsigned_spend,*approved,100000));
    BOOST_CHECK_EQUAL(ShieldStatus(m_node)["bestblockhash"].get_str(),funded.GetHash().GetHex());
    {
        LOCK(cs_main);
        cs.ResetBlockFailureFlags(disconnected);
        manager.RecalculateBestHeader();
    }
    BlockValidationState reconnect_state;
    BOOST_REQUIRE(cs.ActivateBestChain(reconnect_state));
    BOOST_REQUIRE(reconnect_state.IsValid());
    snapshot=wallet_lab::InspectProtected(manager,*owner,*sidecar,pair->commitment,{point,output});
    BOOST_REQUIRE(snapshot);
    BOOST_CHECK(snapshot->tip==valid->GetHash());
    BOOST_CHECK_EQUAL(snapshot->available_verified,0);
    BOOST_CHECK_EQUAL(snapshot->confirmed_reserved,0);
    BOOST_CHECK_EQUAL(snapshot->absent_or_unrelated,2U);
    BOOST_CHECK_EQUAL(ShieldStatus(m_node)["bestblockhash"].get_str(),valid->GetHash().GetHex());
    BOOST_REQUIRE(owner->Lock());
}

// F4E3: the CI harness runs this case in two separate executable invocations.
// Only encrypted databases and the public commitment cross the process boundary.
// This qualifies key recovery, not persistence of the original blockchain.
BOOST_FIXTURE_TEST_CASE(regtest_cross_process_wallet_backup, ProfundusConnectedSetup)
{
    using namespace profundus;
    const char* phase=std::getenv("PROFUNDUS_BACKUP_PHASE");
    if(!phase) return; // normal native suite; explicit two-phase CI below
    const char* root_arg=std::getenv("PROFUNDUS_BACKUP_ROOT");
    BOOST_REQUIRE(root_arg && *root_arg);
    const fs::path root=fs::PathFromString(root_arg);
    BOOST_REQUIRE(root.is_absolute() && fs::is_directory(root));
    const auto external=root/"fixture-backup";
    auto& manager=*m_node.chainman;
    ::wallet::WalletContext context;
    context.args=&m_args;
    m_args.ForceSetArg("-keypool","2");
    const SecureString password{"disposable cross-process fixture passphrase"};
    const auto wallet_dir=m_path_root/"cross-process-wallet";
    const auto sidecar_dir=m_path_root/"cross-process-sidecar";
    BOOST_REQUIRE(fs::create_directory(wallet_dir));
    BOOST_REQUIRE(fs::create_directory(sidecar_dir));
    ::wallet::DatabaseOptions options;
    options.require_format=::wallet::DatabaseFormat::SQLITE;
    options.use_unsafe_sync=false;
    ::wallet::DatabaseStatus status{};
    bilingual_str error;
    std::vector<bilingual_str> warnings;
    auto open=[&](const fs::path& dir) {
        auto db=::wallet::MakeSQLiteDatabase(dir,options,status,error);
        BOOST_REQUIRE(db && status==::wallet::DatabaseStatus::SUCCESS);
        return db;
    };
    if(std::string_view(phase)=="write") {
        BOOST_REQUIRE(fs::create_directory(external));
        options.require_create=true;
        auto owner=::wallet::CWallet::CreateNew(context,"cross-process-source",open(wallet_dir),
            ::wallet::WALLET_FLAG_DESCRIPTORS,error,warnings);
        BOOST_REQUIRE(owner);
        auto sidecar=open(sidecar_dir);
        BOOST_REQUIRE(owner->EncryptWallet(password));
        BOOST_REQUIRE(owner->Unlock(password));
        const auto pair=wallet_lab::CreateWalletRecord(manager,*owner,*sidecar);
        BOOST_REQUIRE(pair);
        BOOST_REQUIRE(owner->Lock());
        BOOST_REQUIRE(owner->GetDatabase().Backup(fs::PathToString(external/"owner.sqlite")));
        BOOST_REQUIRE(sidecar->Backup(fs::PathToString(external/"sidecar.sqlite")));
        {
            std::ofstream file((external/"commitment.bin").std_path(),std::ios::binary);
            file.write(reinterpret_cast<const char*>(pair->commitment.data()),pair->commitment.size());
            file.close();
            BOOST_REQUIRE(file.good());
        }
        BOOST_TEST_MESSAGE("F4E3 writer: encrypted backup pair and public commitment created");
        return;
    }
    BOOST_REQUIRE(std::string_view(phase)=="read");
    tx::Digest commitment{};
    {
        std::ifstream file((external/"commitment.bin").std_path(),std::ios::binary);
        file.read(reinterpret_cast<char*>(commitment.data()),commitment.size());
        BOOST_REQUIRE(file.good());
        BOOST_REQUIRE(file.peek()==std::char_traits<char>::eof());
    }
    BOOST_REQUIRE(fs::copy_file(external/"owner.sqlite",::wallet::SQLiteDataFile(wallet_dir),fs::copy_options::none));
    BOOST_REQUIRE(fs::copy_file(external/"sidecar.sqlite",::wallet::SQLiteDataFile(sidecar_dir),fs::copy_options::none));
    options.require_create=false;
    options.require_existing=true;
    auto owner=::wallet::CWallet::LoadExisting(context,"cross-process-restore",open(wallet_dir),error,warnings);
    BOOST_REQUIRE(owner);
    auto sidecar=open(sidecar_dir);
    BOOST_CHECK(owner->IsLocked());
    BOOST_CHECK(!owner->Unlock(SecureString{"incorrect fixture passphrase"}));
    BOOST_REQUIRE(owner->Unlock(password));
    // Fund the recovered commitment on the new disposable native chain.
    // The writer's chain state is deliberately not reused.
    std::array<std::uint8_t,34> program_bytes{};
    program_bytes[0]=0x52; program_bytes[1]=32;
    std::copy(commitment.begin(),commitment.end(),program_bytes.begin()+2);
    const CScript program(program_bytes.begin(),program_bytes.end());
    const auto pubkey=coinbaseKey.GetPubKey();
    const CScript destination=CScript{} << std::vector<unsigned char>(pubkey.begin(),pubkey.end()) << OP_CHECKSIG;
    const auto cb=m_coinbase_txns.front();
    const CAmount value=cb->vout[0].nValue-2000;
    BOOST_REQUIRE(value>100000);
    const auto funding=CreateValidTransaction({cb},{COutPoint(cb->GetHash(),0)},1,
        {coinbaseKey},{CTxOut{value,program}},std::nullopt,std::nullopt).first;
    CreateAndProcessBlock({funding},destination);
    const COutPoint point(CTransaction(funding).GetHash(),0);
    const auto recovered=wallet_lab::InspectProtected(manager,*owner,*sidecar,commitment,{point});
    BOOST_REQUIRE(recovered);
    BOOST_CHECK_EQUAL(recovered->available_verified,value);
    CMutableTransaction spend;
    spend.version=2;
    spend.vin.emplace_back(point);
    spend.vout.emplace_back(value-100000,destination);
    const CTransaction unsigned_spend(spend);
    const auto approval=wallet_lab::PreviewWalletSpend(manager,*owner,*sidecar,unsigned_spend,commitment);
    BOOST_REQUIRE(approval);
    const auto signed_spend=wallet_lab::SignWalletSpend(manager,*owner,*sidecar,unsigned_spend,*approval,100000);
    BOOST_REQUIRE(signed_spend);
    {
        LOCK(cs_main);
        const auto submitted=manager.ProcessTransaction(MakeTransactionRef(*signed_spend),false);
        BOOST_REQUIRE_MESSAGE(submitted.m_result_type==MempoolAcceptResult::ResultType::VALID,submitted.m_state.ToString());
    }
    const auto mined=CreateAndProcessBlock({*signed_spend},destination);
    {
        LOCK(cs_main);
        auto& cs=manager.ActiveChainstate();
        BOOST_CHECK(cs.m_chain.Tip()->GetBlockHash()==mined.GetHash());
        BOOST_CHECK(!cs.CoinsTip().HaveCoin(point));
        BOOST_CHECK(cs.CoinsTip().HaveCoin(COutPoint(CTransaction(*signed_spend).GetHash(),0)));
    }
    BOOST_REQUIRE(owner->Lock());
    BOOST_TEST_MESSAGE("F4E3 reader: independent process restored keys and mined protected spend");
}

BOOST_AUTO_TEST_SUITE_END()
