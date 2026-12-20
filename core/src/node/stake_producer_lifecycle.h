// SPDX-License-Identifier: MIT
#pragma once

namespace node::stake_producer {
// Local producer lifecycle only: neither helper grants consensus validity.
// The caller must hold cs_main throughout each call and any subsequent
// inspection of the returned index. Never retain the pointer across a reorg.
template <typename Index, typename Hash>
bool ParentIsCurrent(const Index* tip, const Hash& parent)
{
    return tip && tip->GetBlockHash() == parent;
}

// Call ONLY after successful native block admission. An indexed block may
// still be on a side chain; do not report it as locally produced/accepted.
// Coin-specific post-admission checks remain the caller's responsibility.
template <typename Manager, typename Hash>
const auto* FindActiveAcceptedBlock(Manager& manager, const Hash& hash)
{
    const auto* accepted = manager.m_blockman.LookupBlockIndex(hash);
    return accepted && manager.ActiveChain().Contains(accepted) ? accepted : nullptr;
}
} // namespace node::stake_producer
