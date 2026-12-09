// SPDX-License-Identifier: MIT
#pragma once
#include <wallet/db.h>
#include <wallet_keys.hpp>
#include <consensus/amount.h>
#include <primitives/transaction.h>
#include <primitives/block.h>
#include <uint256.h>

class CCoinsViewCache;
class ChainstateManager;
namespace wallet { class CWallet; }
#include <ios>
#include <utility>

namespace profundus::wallet_native {
// First native custody candidate: exactly one independent keypair in an
// encrypted descriptor wallet DB. Regtest genesis only. No receiving
// address or spending RPC, automatic migration, or balance registration.
inline const std::string RECORD_KEY{"uminta-protected-record-v1"};
struct Record {
    std::uint32_t version{1};
    tx::Digest chain{},commitment{};
    std::array<unsigned char,48> wrapped{};
    wallet::Envelope encrypted{};
    template<typename Stream> void Serialize(Stream& s) const {
        s << version << chain << commitment << wrapped << encrypted;
    }
    template<typename Stream> void Unserialize(Stream& s) {
        s >> version >> chain >> commitment >> wrapped >> encrypted;
        if(version!=1 || !s.empty()) throw std::ios_base::failure("invalid native protected record");
    }
};
// Structural startup validation never claims cryptographic ownership.
[[nodiscard]] bool ValidateRecord(::wallet::DatabaseBatch& batch,bool flagged) noexcept;
// Public commitment for transaction discovery only. Caller holds cs_wallet.
// Structural association is not authenticated ownership or spendability.
[[nodiscard]] std::optional<CScript> TrackedScript(::wallet::CWallet& owner) noexcept;
// Record successful full historical rescan coverage in the same wallet DB.
[[nodiscard]] bool MarkCoverage(::wallet::CWallet& owner,const uint256& scanned_tip) noexcept;
// New keys only; atomic record + mandatory immutable format flag.
// An unlocked encrypted local descriptor wallet is required.
[[nodiscard]] std::optional<wallet::PublicPair> CreateRecord(
    ::wallet::CWallet& owner,const uint256& genesis) noexcept;
[[nodiscard]] std::optional<wallet::PublicPair> RecoverRecord(
    ::wallet::CWallet& owner,const uint256& genesis) noexcept;
// Internal one-shot producer; explicit eligible outpoint, current slot,
// authenticated active parent, locked/reserved output exclusion, no submission.
// No arbitrary digest signing API or private-key export.
[[nodiscard]] std::optional<CBlock> BuildStakeCandidate(
    ChainstateManager& manager,::wallet::CWallet& owner,const COutPoint& point) noexcept;
} // namespace profundus::wallet_native

namespace profundus::wallet_lab {
// Disposable database adapter only. Never write to a real wallet.dat. This record is deliberately outside production wallet loading,
// feature flags, address generation and migration. No KDF or key source
// is selected here; the caller supplies a dedicated authenticated key.
using RecordKey = std::pair<std::string,std::pair<tx::Digest,tx::Digest>>;
[[nodiscard]] RecordKey Key(const tx::Digest& chain,const tx::Digest& commitment);
struct Record {
    std::uint32_t version{1};
    wallet::Envelope encrypted{};
    template<typename Stream> void Serialize(Stream& s) const {
        s << version << encrypted;
    }
    template<typename Stream> void Unserialize(Stream& s) {
        s >> version >> encrypted;
        if(version!=1 || !s.empty()) throw std::ios_base::failure("invalid lab envelope record");
    }
};
// Caller owns the transaction, rollback on false, and database isolation.
// Verify ownership before writing; never overwrite or commit here.
[[nodiscard]] bool Store(::wallet::DatabaseBatch& batch,const tx::Digest& chain,
    const tx::Digest& commitment,tx::Bytes wrapping_key,const wallet::Envelope& encrypted) noexcept;
// Structural read only; callers must not infer ownership from existence.
[[nodiscard]] std::optional<Record> ReadEncrypted(::wallet::DatabaseBatch& batch,
    const tx::Digest& chain,const tx::Digest& commitment) noexcept;
[[nodiscard]] std::optional<wallet::PublicPair> Recover(::wallet::DatabaseBatch& batch,
    const tx::Digest& chain,const tx::Digest& commitment,tx::Bytes wrapping_key) noexcept;
// No retained unlock state; an empty/mismatched key fails closed.
// Signing a candidate digest is not approval, funding or broadcasting.
[[nodiscard]] std::optional<std::vector<std::uint8_t>> Sign(::wallet::DatabaseBatch& batch,
    const tx::Digest& chain,const tx::Digest& commitment,const tx::Digest& spending,
    tx::Bytes wrapping_key) noexcept;

// Laboratory approval snapshot, not a wallet unlock or authenticated user
// approval token. The caller must hold the relevant view/wallet locks and
// explicitly approve the preview and fee cap. No production key custody.
// Initial scope: all inputs belong to the same protected record; no
// coinbase, partial signing, legacy inputs, PSBT, or broadcasting.
struct SpendPreview {
    tx::Digest chain,commitment,transaction_digest;
    uint256 tip;
    int spend_height;
    CAmount fee;
    validation::LabEncoding encoding;
    bool operator==(const SpendPreview&) const = default;
};
[[nodiscard]] std::optional<SpendPreview> PreviewSpend(
    const CTransaction& unsigned_tx,const CCoinsViewCache& coins,
    const uint256& genesis,int spend_height,const tx::Digest& commitment,
    validation::LabEncoding encoding,bool allow_mature_coinbase=false) noexcept;
// Recompute from the current authenticated view. Never return a partially
// signed transaction; keep the caller's unsigned transaction unchanged.
// Approval covers all inputs/outputs, amounts, scripts, sequences, locktime,
// version, chain and tip. Native script/locktime policy and activation still
// require independent validation; this is not a production spend API.
[[nodiscard]] std::optional<CMutableTransaction> SignApprovedSpend(
    ::wallet::DatabaseBatch& batch,const CTransaction& unsigned_tx,
    const CCoinsViewCache& coins,const uint256& genesis,int spend_height,
    const SpendPreview& approved,CAmount max_fee,tx::Bytes wrapping_key) noexcept;

// Native encrypted-wallet bridge for the explicit disposable regtest
// fixture. Sidecar must be separate from the detached fixture CWallet DB.
// No address generation, automatic migration, balance registration,
// production key format, RPC or broadcasting.
[[nodiscard]] std::optional<wallet::PublicPair> CreateWalletRecord(
    ChainstateManager& manager,::wallet::CWallet& owner,::wallet::WalletDatabase& sidecar) noexcept;
[[nodiscard]] std::optional<SpendPreview> PreviewWalletSpend(
    ChainstateManager& manager,::wallet::CWallet& owner,::wallet::WalletDatabase& sidecar,
    const CTransaction& unsigned_tx,const tx::Digest& commitment) noexcept;
[[nodiscard]] std::optional<CMutableTransaction> SignWalletSpend(
    ChainstateManager& manager,::wallet::CWallet& owner,::wallet::WalletDatabase& sidecar,
    const CTransaction& unsigned_tx,const SpendPreview& approved,CAmount max_fee) noexcept;

// Explicit outpoint inventory only, not a complete wallet scan or a
// second wallet balance. Each observed value appears in exactly one bucket.
struct OwnershipSnapshot {
    uint256 tip;
    CAmount available_verified{}, confirmed_reserved{}, confirmed_immature{},
        confirmed_unverified{}, pending_incoming{};
    std::size_t absent_or_unrelated{};
};
[[nodiscard]] std::optional<OwnershipSnapshot> InspectProtected(
    ChainstateManager& manager,::wallet::CWallet& owner,::wallet::WalletDatabase& sidecar,
    const tx::Digest& commitment,const std::vector<COutPoint>& points) noexcept;

// Voluntary legacy-to-protected migration, initially one confirmed
// wallet-owned non-coinbase input, one recovered protected destination,
// optional wallet-owned legacy change. Never submits or credits funds.
struct MigrationPreview {
    tx::Digest chain,commitment;
    uint256 tip;
    Txid unsigned_id;
    int spend_height;
    CAmount input_value,protected_value,change,fee;
    bool operator==(const MigrationPreview&) const = default;
};
[[nodiscard]] std::optional<MigrationPreview> PreviewMigration(
    ChainstateManager& manager,::wallet::CWallet& owner,::wallet::WalletDatabase& sidecar,
    const CTransaction& unsigned_tx,const tx::Digest& commitment) noexcept;
[[nodiscard]] std::optional<CMutableTransaction> SignMigration(
    ChainstateManager& manager,::wallet::CWallet& owner,::wallet::WalletDatabase& sidecar,
    const CTransaction& unsigned_tx,const MigrationPreview& approved,CAmount max_fee) noexcept;
}

namespace profundus::wallet_native {
// Build an unsigned payment using explicitly selected authenticated native
// protected inputs. All surplus returns to the same protected commitment.
// No signing, broadcast, reservation or automatic selection.
[[nodiscard]] std::optional<CMutableTransaction> BuildProtectedPayment(
    ChainstateManager& manager,::wallet::CWallet& owner,
    const std::vector<COutPoint>& points,const CScript& destination,
    CAmount amount,CAmount fee) noexcept;
// Offline candidate only. Explicit transaction preview and approval bind
// chain, active tip, all input/output data and the fee. No broadcast.
[[nodiscard]] std::optional<wallet_lab::SpendPreview> PreviewSpend(
    ChainstateManager& manager,::wallet::CWallet& owner,const CTransaction& transaction) noexcept;
[[nodiscard]] std::optional<CMutableTransaction> SignSpend(
    ChainstateManager& manager,::wallet::CWallet& owner,const CTransaction& transaction,
    const uint256& approved_tip,const tx::Digest& approved_digest,CAmount max_fee) noexcept;
// Explicit inventory: no claim that the supplied outpoints are exhaustive.
[[nodiscard]] std::optional<wallet_lab::OwnershipSnapshot> InspectOutputs(
    ChainstateManager& manager,::wallet::CWallet& owner,const std::vector<COutPoint>& points) noexcept;
struct TrackedInventory {
    wallet_lab::OwnershipSnapshot balance;
    std::vector<COutPoint> eligible;
    size_t tracked_outputs{};
    bool full_rescan_covered{false};
    CAmount eligible_amount{0}; // Sum of authenticated staking weight, not total UTXO face value.
    std::vector<std::pair<COutPoint,CAmount>> spendable; // authenticated unreserved mature payment inputs
};
// Derived from persisted wallet transactions and authenticated active coins.
// Full historical coverage requires a successful rescan of a marked wallet.
[[nodiscard]] std::optional<TrackedInventory> InspectTracked(
    ChainstateManager& manager,::wallet::CWallet& owner) noexcept;
}
