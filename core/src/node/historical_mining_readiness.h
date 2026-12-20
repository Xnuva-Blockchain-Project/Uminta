// SPDX-License-Identifier: MIT
#ifndef BITCOIN_NODE_HISTORICAL_MINING_READINESS_H
#define BITCOIN_NODE_HISTORICAL_MINING_READINESS_H

#include <arith_uint256.h>
#include <chain.h>
#include <uint256.h>

#include <cstdint>

namespace xnuva::readiness {

// Local block-template policy only. Caller holds cs_main. Policy and
// historical checkpoint values belong to the individual network.
template <typename ChainIdentityPolicy>
inline bool CanCreateProductionBlock(const ChainIdentityPolicy& policy,
                                     const CBlockIndex* tip, bool initial_download,
                                     bool has_peer)
{
    if (!policy.production_block_creation_enabled || initial_download ||
        !has_peer || !tip || policy.buried_anchor_height < 1 ||
        tip->nHeight < policy.buried_anchor_height) return false;

    const auto genesis_hash = uint256::FromHex(policy.genesis_hash);
    const auto block1_hash = uint256::FromHex(policy.block1_hash);
    const auto anchor_hash = uint256::FromHex(policy.buried_anchor_hash);
    const auto work = uint256::FromHex(policy.minimum_chainwork);
    if (!genesis_hash || !block1_hash || !anchor_hash || !work ||
        genesis_hash->IsNull() || block1_hash->IsNull() ||
        anchor_hash->IsNull() || work->IsNull()) return false;

    const auto* genesis = tip->GetAncestor(0);
    const auto* block1 = tip->GetAncestor(1);
    const auto* anchor = tip->GetAncestor(policy.buried_anchor_height);
    return genesis && genesis->phashBlock && genesis->GetBlockHash() == *genesis_hash &&
           block1 && block1->phashBlock && block1->GetBlockHash() == *block1_hash &&
           anchor && anchor->phashBlock && anchor->GetBlockHash() == *anchor_hash &&
           anchor->nChainWork >= UintToArith256(*work) &&
           tip->nChainWork >= UintToArith256(*work);
}

// Exact-parent recovery; never changes IBD or consensus validity.
template <typename ChainIdentityPolicy, typename StaleTipRecoveryPolicy>
inline bool CanRecoverStaleTip(const ChainIdentityPolicy& identity,
                               const StaleTipRecoveryPolicy& recovery,
                               const CBlockIndex* tip, const CBlockIndex* best_header,
                               bool loading, bool has_peer, bool opted_in, int64_t now)
{
    if (!opted_in || loading || !tip || tip != best_header ||
        tip->nHeight != recovery.height || !tip->phashBlock ||
        !tip->IsValid(BLOCK_VALID_SCRIPTS) ||
        tip->GetBlockTime() > now - 2 * 60 * 60 ||
        tip->GetBlockTime() < now - 7 * 24 * 60 * 60) return false;
    const auto hash = uint256::FromHex(recovery.hash);
    const auto work = uint256::FromHex(recovery.chainwork);
    return hash && work && !hash->IsNull() && !work->IsNull() &&
           tip->GetBlockHash() == *hash && tip->nChainWork == UintToArith256(*work) &&
           xnuva::readiness::CanCreateProductionBlock(identity, tip, /*initial_download=*/false, has_peer);
}

} // namespace xnuva::readiness

#endif // BITCOIN_NODE_HISTORICAL_MINING_READINESS_H
