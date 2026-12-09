#ifndef XNUVA_CHAIN_IDENTITY_SECURITY_H
#define XNUVA_CHAIN_IDENTITY_SECURITY_H

#include <arith_uint256.h>
#include <chain.h>
#include <kernel/mainnet_identity_candidate.h>
#include <kernel/chainparams.h>
#include <consensus/founding_issuance_record.h>
#include <optional>
#include <uint256.h>

#include <algorithm>
#include <cstdint>
#include <string_view>

namespace xnuva::security {

// Local block-template policy, not a new block validity or consensus rule.
struct ChainIdentityPolicy {
    int buried_anchor_height;
    std::string_view genesis_hash;
    std::string_view block1_hash;
    std::string_view buried_anchor_hash;
    std::string_view minimum_chainwork;
    bool production_block_creation_enabled;
};

// No inherited network anchor is valid for Uminta. Fail closed until independent qualification.
inline constexpr ChainIdentityPolicy MAINNET_CHAIN_IDENTITY_POLICY{
    /* buried_anchor_height = */ 0,
    /* genesis_hash = */ xnuva::founding::mainnet_candidate::GENESIS_BLOCK_ID,
    /* block1_hash = */ "",
    /* buried_anchor_hash = */ "",
    /* minimum_chainwork = */ "",
    /* production_block_creation_enabled = */ xnuva::founding::mainnet_candidate::RELEASE_ENABLED,
};

// Independent explicit release gate. No CLI option can lift the public
// peer hold; use the same decision in startup, receive and send paths.
inline constexpr bool MAINNET_PUBLIC_PEERS_ENABLED=xnuva::founding::mainnet_candidate::RELEASE_ENABLED;
inline bool FoundingPublicPeersEnabled(const CChainParams& params)
{
    const auto& c=params.GetConsensus();
    return MAINNET_PUBLIC_PEERS_ENABLED &&
        MAINNET_CHAIN_IDENTITY_POLICY.production_block_creation_enabled &&
        params.GetChainType()==ChainType::MAIN &&
        c.hashGenesisBlock==uint256{xnuva::founding::mainnet_candidate::GENESIS_BLOCK_ID} &&
        c.founding_issuance_limits &&
        xnuva::founding::MatchesProductionLimits(*c.founding_issuance_limits) &&
        !c.founding_custody_only && params.MessageStart()==xnuva::founding::mainnet_candidate::MAGIC &&
        c.founding_development_script.size()==xnuva::founding::mainnet_candidate::DEVELOPMENT_SCRIPT.size() &&
        !c.founding_development_script.empty() &&
        std::equal(c.founding_development_script.begin(),c.founding_development_script.end(),
            xnuva::founding::mainnet_candidate::DEVELOPMENT_SCRIPT.begin()) &&
        c.founding_adaptive && c.founding_shield && c.founding_shield->Valid();
}

// Caller holds cs_main when inspecting the live block index.
// The explicit policy parameter permits isolated positive and negative tests.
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

// A local operator-controlled observation from a separately validating node.
// The caller must obtain this through an authenticated read-only path; a peer
// count, handshake or empty headers reply is not an observation.
struct RecoveryObservation {
    int64_t observed_at;
    int height;
    uint256 hash;

    bool Matches(const CBlockIndex* tip, int64_t now) const
    {
        return tip && tip->phashBlock && height > 0 && height == tip->nHeight &&
            !hash.IsNull() && hash == tip->GetBlockHash() &&
            observed_at > 0 && observed_at <= now && now - observed_at <= 120;
    }
};

inline bool AgeOnlyInitialDownload(const CBlockIndex* tip, const arith_uint256& minimum_work,
                                   int64_t now, int64_t max_tip_age)
{
    return tip && max_tip_age >= 0 && tip->nChainWork >= minimum_work &&
        tip->GetBlockTime() < now - max_tip_age;
}

// Founding mode is an explicit identity policy (anchor height zero, no
// historical anchors). It is not enabled by the held default policy.
// The caller supplies the active chainstate's authenticated issuance record,
// under cs_main. Genesis bootstrap and independently corroborated age-only
// recovery are local readiness exceptions; neither changes global IBD.
inline bool CanCreateFoundingBlock(const ChainIdentityPolicy& policy,
                                   const uint256& configured_genesis,
                                   const CBlockIndex* tip, const CBlockIndex* best_header,
                                   const std::optional<xnuva::founding::IssuanceRecord>& record,
                                   bool loading, bool initial_download, bool has_peer,
                                   bool opted_in, int64_t now,
                                   const std::optional<RecoveryObservation>& observation = std::nullopt,
                                   bool age_only_ibd = false,
                                   bool native_corroborated = false)
{
    if (!opted_in || !policy.production_block_creation_enabled ||
        policy.buried_anchor_height != 0 || !policy.block1_hash.empty() ||
        !policy.buried_anchor_hash.empty() || !policy.minimum_chainwork.empty() ||
        loading || !has_peer || !tip || tip != best_header ||
        !tip->phashBlock || tip->nHeight < 0 || !record ||
        !record->WellFormed() || !record->hybrid.Tracked() ||
        record->height != tip->nHeight || record->block != tip->GetBlockHash()) return false;
    const auto expected = uint256::FromHex(policy.genesis_hash);
    const auto* genesis = tip->GetAncestor(0);
    if (!expected || expected->IsNull() || configured_genesis != *expected ||
        !genesis || !genesis->phashBlock || genesis->GetBlockHash() != *expected) return false;
    if (tip->nHeight == 0) {
        return !tip->pprev && tip->IsValid(BLOCK_VALID_TRANSACTIONS) &&
            record->hybrid.Is(xnuva::founding::HybridProof::Genesis);
    }
    if (!tip->IsValid(BLOCK_VALID_SCRIPTS) || !tip->pprev ||
        !tip->pprev->phashBlock || record->parent != tip->pprev->GetBlockHash()) return false;
    const bool fresh = tip->GetBlockTime() >= now - 2 * 60 * 60;
    if (fresh && !initial_download) return true;
    // The exception applies only to an expired parent or age-only IBD.
    return (!initial_download || age_only_ibd) && (!fresh || age_only_ibd) &&
        (native_corroborated || (observation && observation->Matches(tip, now)));
}

// Local, explicitly opted-in recovery for one independently corroborated parent.
// This never changes IBD state, chain selection, proof of work or block validity.
struct StaleTipRecoveryPolicy {
    int height;
    std::string_view hash;
    std::string_view chainwork;
};
inline constexpr StaleTipRecoveryPolicy MAINNET_STALE_TIP_RECOVERY{
    -1, "", "",
};

// Caller holds cs_main. The temporary recovery exception applies only to mining
// on this exact fully validated parent, never to a different or unknown tip.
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
           CanCreateProductionBlock(identity, tip, /*initial_download=*/false, has_peer);
}

} // namespace xnuva::security

#endif // XNUVA_CHAIN_IDENTITY_SECURITY_H
