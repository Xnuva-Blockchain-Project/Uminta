// SPDX-License-Identifier: MIT
#ifndef BITCOIN_TXDB_BATCH_HELPERS_H
#define BITCOIN_TXDB_BATCH_HELPERS_H

#include <cstddef>
#include <vector>

namespace xnuva::chainstate {

// Stage the existing interrupted-transition marker in the caller's batch.
// No disk write, key format change, or ledger policy decision occurs here.
template <typename Batch, typename Key, typename Hash>
void BeginCoinTransition(Batch& batch, const Key& best_key, const Key& heads_key,
                         const Hash& new_tip, const Hash& old_tip)
{
    batch.Erase(best_key);
    batch.Write(heads_key, std::vector<Hash>{new_tip, old_tip});
}

template <typename Batch, typename Key, typename Hash>
void FinishCoinTransition(Batch& batch, const Key& best_key, const Key& heads_key,
                          const Hash& new_tip)
{
    batch.Erase(heads_key);
    batch.Write(best_key, new_tip);
}

// Preserve the original dirty-entry order, cursor advance and strict batch
// size threshold. The caller controls durability (including per-ledger
// synchronous writes), error propagation, logging and crash simulation.
template <typename CoinEntry, typename Cursor, typename Batch, typename PartialWriter>
std::size_t StageCoinEntries(Cursor& cursor, Batch& batch,
                             std::size_t batch_write_bytes, PartialWriter write_partial)
{
    std::size_t count{0};
    for (auto it{cursor.Begin()}; it != cursor.End();) {
        if (it->second.IsDirty()) {
            CoinEntry entry(&it->first);
            if (it->second.coin.IsSpent()) {
                batch.Erase(entry);
            } else {
                batch.Write(entry, it->second.coin);
            }
        }
        count++;
        it = cursor.NextAndMaybeErase(*it);
        if (batch.ApproximateSize() > batch_write_bytes) {
            write_partial();
        }
    }
    return count;
}

} // namespace xnuva::chainstate

#endif // BITCOIN_TXDB_BATCH_HELPERS_H
