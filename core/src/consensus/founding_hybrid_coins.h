// SPDX-License-Identifier: MIT
#pragma once
#include <consensus/founding_hybrid.h>
#include <script/verify_flags.h>

namespace xnuva::founding {
// Isolated full-proof coin transition. Caller supplies the contextual script
// flags and must complete block framing/witness, time, and Quantum Shield
// admission before this can be used by the network. Never a P2P entry point.
// Returned undo must be persisted before flushing the enclosing chainstate.
std::optional<CBlockUndo> ConnectHybridCoins(const HybridPolicy& policy,
    const Consensus::Params& params, CBlockIndex& parent, CCoinsViewCache& view,
    const CBlock& block, std::span<const unsigned char> signature,
    script_verify_flags flags, bool template_only=false,
    HybridProofFailure* failure=nullptr) EXCLUSIVE_LOCKS_REQUIRED(cs_main);
// Strict rollback of an authenticated committed block. Recovery uses the
// exact block and checksum-authenticated undo from the native block store.
bool DisconnectHybridCoins(const HybridPolicy& policy, const Consensus::Params& params,
    CBlockIndex& parent, CCoinsViewCache& view, const CBlock& block,
    const CBlockUndo& undo, std::span<const unsigned char> signature)
    EXCLUSIVE_LOCKS_REQUIRED(cs_main);
// Idempotent rollforward during a previously recorded DB head transition.
// Only for verified block/undo data, not for accepting a new block.
bool ReplayHybridCoins(const HybridPolicy& policy, const Consensus::Params& params,
    CBlockIndex& parent, CCoinsViewCache& view, const CBlock& block,
    const CBlockUndo& undo, std::span<const unsigned char> signature)
    EXCLUSIVE_LOCKS_REQUIRED(cs_main);
} // namespace xnuva::founding
