// SPDX-License-Identifier: MIT
// Isolated encrypted-envelope database operations; caller owns transactions.
#include <wallet/profundus_record_store.h>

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

} // namespace profundus::wallet_lab
