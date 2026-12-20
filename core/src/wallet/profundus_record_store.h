// SPDX-License-Identifier: MIT
#pragma once
#include <wallet/db.h>
#include <wallet_keys.hpp>
#include <cstdint>
#include <ios>
#include <optional>
#include <string>
#include <utility>
#include <vector>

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

} // namespace profundus::wallet_lab
