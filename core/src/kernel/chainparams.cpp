// Copyright (c) 2009-present The Bitcoin Core developers
// Copyright (c) 2026 The XNUVA Blockchain Project
// Distributed under the MIT software license, see COPYING.
// Founding isolation hold: no legacy network can be constructed by Uminta.
#include <kernel/chainparams.h>
#include <kernel/founding_genesis.h>
#include <kernel/founding_genesis_proof.h>
#include <algorithm>
#include <kernel/regtest_genesis_vector.h>
#include <consensus/founding_monetary_policy.h>
#include <arith_uint256.h>
#include <limits>
#include <stdexcept>

namespace {
[[noreturn]] void FoundingHold()
{
    throw std::runtime_error("Uminta founding hold: independent genesis and native consensus are not yet qualified");
}
}

std::optional<Consensus::Params> CChainParams::MainnetConsensusCandidate(const CScript& development)
{
    using namespace xnuva::founding;
    // A dedicated standard witness or protected receiving script is allowed.
    // Wallet encryption is not consensus. Shape alone is not proof of custody.
    const bool standard=(development.size()==22 && development[0]==OP_0 && development[1]==20) ||
        (development.size()==34 && development[0]==OP_1 && development[1]==32);
    const bool protected_output=development.size()==34 && development[0]==OP_2 && development[1]==32;
    if ((!standard && !protected_output) ||
        std::all_of(development.begin()+2,development.end(),[](unsigned char b){return b==0;})) return {};
    const auto genesis=VerifiedMainnetGenesisCandidate();
    if (!genesis) return {};
    Consensus::Params c{};
    c.hashGenesisBlock=genesis->GetHash();
    c.nSubsidyHalvingInterval=std::numeric_limits<int>::max();
    c.nRecoveryActivationHeight=-1;
    c.BIP34Height=1;
    c.BIP65Height=1;
    c.BIP66Height=1;
    c.CSVHeight=1;
    c.SegwitHeight=1;
    c.MinBIP9WarningHeight=1;
    c.vDeployments[Consensus::DEPLOYMENT_TESTDUMMY].bit=28;
    c.vDeployments[Consensus::DEPLOYMENT_TAPROOT].bit=2;
    c.vDeployments[Consensus::DEPLOYMENT_TAPROOT].nStartTime=Consensus::BIP9Deployment::ALWAYS_ACTIVE;
    c.vDeployments[Consensus::DEPLOYMENT_TAPROOT].nTimeout=Consensus::BIP9Deployment::NO_TIMEOUT;
    c.randomx_activation_height=1;
    c.randomx_seed_epoch_length=RANDOMX_SEED_EPOCH_BLOCKS;
    arith_uint256 work,stake;
    work.SetCompact(mainnet_candidate::WORK_LIMIT_BITS);
    stake.SetCompact(mainnet_candidate::STAKE_LIMIT_BITS);
    c.powLimit=ArithToUint256(work);
    c.fPowAllowMinDifficultyBlocks=false;
    c.fPowNoRetargeting=false;
    c.enforce_BIP94=false;
    c.nPowTargetSpacing=TARGET_BLOCK_SECONDS;
    c.nPowTargetTimespan=TARGET_BLOCK_SECONDS*RANDOMX_SEED_EPOCH_BLOCKS;
    c.founding_issuance_limits=PRODUCTION_ISSUANCE_LIMITS;
    c.founding_development_script.assign(development.begin(),development.end());
    c.founding_adaptive=Consensus::Params::FoundingAdaptiveParams{
        ArithToUint256(stake),mainnet_candidate::STAKE_TIMESTAMP_MASK,
        mainnet_candidate::RETARGET_INTERVALS,mainnet_candidate::BRANCH_STEPS,
        mainnet_candidate::BRANCH_CACHE_BYTES,mainnet_candidate::BRANCH_SCRATCH_BYTES,
        mainnet_candidate::INITIAL_WORK_BITS,mainnet_candidate::INITIAL_STAKE_BITS};
    c.founding_genesis=Consensus::Params::FoundingGenesisVector{
        uint256{mainnet_candidate::SEED},uint256{mainnet_candidate::GENESIS_MERKLE},
        uint256{mainnet_candidate::GENESIS_PROOF}};
    c.founding_shield=Consensus::Params::FoundingShieldParams{
        Consensus::Params::FoundingShieldParams::Encoding::genesis_bound_v2_candidate,
        mainnet_candidate::SHIELD_AUTHORIZATION_COST,mainnet_candidate::SHIELD_BLOCK_LIMIT};
    if (!c.founding_shield->Valid()) return {};
    c.nMinimumChainWork.SetNull();
    c.defaultAssumeValid.SetNull();
    return c;
}

std::unique_ptr<CChainParams> CChainParams::MainnetIdentityCandidate()
{
    using namespace xnuva::founding;
    const auto block=VerifiedMainnetGenesisCandidate();
    if (!block) throw std::runtime_error("Uminta mainnet genesis verification failed");
    std::unique_ptr<CChainParams> p(new CChainParams());
    p->genesis=*block;
    p->m_chain_type=ChainType::MAIN;
    p->pchMessageStart=mainnet_candidate::MAGIC;
    p->nDefaultPort=mainnet_candidate::P2P_PORT;
    p->bech32_hrp=std::string{mainnet_candidate::BECH32_HRP};
    // Provisional independent address and key prefixes, shared with eventual mainnet.
    p->base58Prefixes[PUBKEY_ADDRESS]={0xca,0x01,0x11,0xb9};
    p->base58Prefixes[SCRIPT_ADDRESS]={0xca,0x01,0x11,0xba};
    p->base58Prefixes[SCRIPT_ADDRESS2]=p->base58Prefixes[SCRIPT_ADDRESS];
    p->base58Prefixes[SECRET_KEY]={0xca,0x01,0x11,0xbb};
    p->base58Prefixes[EXT_PUBLIC_KEY]={0xca,0x01,0x11,0xbc};
    p->base58Prefixes[EXT_SECRET_KEY]={0xca,0x01,0x11,0xbd};
    p->nPruneAfterHeight=1000;
    p->m_assumed_blockchain_size=0;
    p->m_assumed_chain_state_size=0;
    p->fDefaultConsistencyChecks=false;
    p->m_is_mockable_chain=false;
    p->chainTxData={mainnet_candidate::GENESIS_TIME,1,0.0};
    p->m_headers_sync_params={32,256};
    return p;
}
std::unique_ptr<const CChainParams> CChainParams::MainnetCustodySetup()
{
    using namespace xnuva::founding;
    auto p=MainnetIdentityCandidate();
    auto& c=p->consensus;
    c=Consensus::Params{};
    c.founding_custody_only=true;
    c.nRecoveryActivationHeight=-1;
    c.hashGenesisBlock=p->genesis.GetHash();
    c.founding_genesis=Consensus::Params::FoundingGenesisVector{
        uint256{mainnet_candidate::SEED},uint256{mainnet_candidate::GENESIS_MERKLE},
        uint256{mainnet_candidate::GENESIS_PROOF}};
    arith_uint256 limit;
    limit.SetCompact(mainnet_candidate::WORK_LIMIT_BITS);
    c.powLimit=ArithToUint256(limit);
    c.nSubsidyHalvingInterval=std::numeric_limits<int>::max();
    c.BIP34Height=c.BIP65Height=c.BIP66Height=c.CSVHeight=c.SegwitHeight=c.MinBIP9WarningHeight=1;
    c.randomx_activation_height=1;
    c.randomx_seed_epoch_length=RANDOMX_SEED_EPOCH_BLOCKS;
    c.nPowTargetSpacing=TARGET_BLOCK_SECONDS;
    c.nPowTargetTimespan=TARGET_BLOCK_SECONDS*RANDOMX_SEED_EPOCH_BLOCKS;
    return p;
}
std::unique_ptr<const CChainParams> CChainParams::Main()
{
    using namespace xnuva::founding;
    // No runtime recipient override. All nodes use the same compiled policy.
    if (mainnet_candidate::DEVELOPMENT_SCRIPT.empty())
        throw std::runtime_error("Uminta mainnet requires the owner's public development receiving script");
    const CScript development(mainnet_candidate::DEVELOPMENT_SCRIPT.begin(),
                              mainnet_candidate::DEVELOPMENT_SCRIPT.end());
    const auto c=MainnetConsensusCandidate(development);
    if (!c) throw std::runtime_error("Uminta invalid production consensus profile");
    if (!mainnet_candidate::RELEASE_ENABLED) FoundingHold();
    auto p=MainnetIdentityCandidate();
    p->consensus=*c;
    // BIP155 CService: IPv4 network ID, address length, address, big-endian port.
    // Existing public Uminta relay (84.247.164.62:28342). A discovery hint only;
    // no special peer trust, forced connection, or recovery quorum exemption.
    p->vFixedSeeds={0x01,0x04,0x54,0xf7,0xa4,0x3e,0x6e,0xb6};
    return p;
}
std::unique_ptr<const CChainParams> CChainParams::TestNet() { FoundingHold(); }
std::unique_ptr<const CChainParams> CChainParams::TestNet4() { FoundingHold(); }
std::unique_ptr<const CChainParams> CChainParams::SigNet(const SigNetOptions&) { FoundingHold(); }
std::unique_ptr<const CChainParams> CChainParams::RegTest(const RegTestOptions&) { FoundingHold(); }

// Candidate identity for an isolated development fixture; not a production network.
std::unique_ptr<const CChainParams> CChainParams::RegTestForQualification(bool operational)
{
    using namespace xnuva::founding;
    std::unique_ptr<CChainParams> p(new CChainParams());
    p->consensus = Consensus::Params{};
    p->m_chain_type = ChainType::REGTEST;
    p->genesis = ConstructGenesis(regtest::TIME, regtest::BITS, regtest::NONCE);
    if (p->genesis.GetHash() != uint256{regtest::BLOCK_ID} ||
        p->genesis.hashMerkleRoot != uint256{regtest::MERKLE}) {
        throw std::runtime_error("Uminta qualification genesis identity mismatch");
    }
    auto& c = p->consensus;
    c.hashGenesisBlock = p->genesis.GetHash();
    // Inherited halving field is not an authorisation for ordinary issuance.
    c.nSubsidyHalvingInterval = std::numeric_limits<int>::max();
    c.nRecoveryActivationHeight = -1;
    c.BIP34Height = 1;
    c.BIP65Height = 1;
    c.BIP66Height = 1;
    c.CSVHeight = 1;
    c.SegwitHeight = 1;
    c.MinBIP9WarningHeight = 1;
    // Deployment behaviour and witness/address policy require separate qualification.
    c.vDeployments[Consensus::DEPLOYMENT_TESTDUMMY].bit = 28;
    c.vDeployments[Consensus::DEPLOYMENT_TAPROOT].bit = 2;
    // Height zero has its independently pinned, non-circular RandomX seed.
    // The existing shared module selects contextual RandomX at every height >= 1.
    c.randomx_activation_height = 1;
    c.randomx_seed_epoch_length = RANDOMX_SEED_EPOCH_BLOCKS;
    arith_uint256 target;
    target.SetCompact(regtest::BITS);
    c.powLimit = ArithToUint256(target);
    c.fPowAllowMinDifficultyBlocks = false;
    c.fPowNoRetargeting = true; // isolated deterministic regtest only
    c.enforce_BIP94 = false;
    c.nPowTargetSpacing = TARGET_BLOCK_SECONDS;
    c.nPowTargetTimespan = TARGET_BLOCK_SECONDS * RANDOMX_SEED_EPOCH_BLOCKS;
    if (operational) {
        // Disposable native runtime only; no approved mainnet allocation or recipient.
        c.founding_issuance_limits = IssuanceLimits{40'000'000 * ATOMS_PER_UNIT,
            50'000'000 * ATOMS_PER_UNIT,10'000'000 * ATOMS_PER_UNIT};
        c.founding_development_script = {OP_2}; // fixture only; not a real wallet
        c.vDeployments[Consensus::DEPLOYMENT_TAPROOT].nStartTime = Consensus::BIP9Deployment::ALWAYS_ACTIVE;
        c.vDeployments[Consensus::DEPLOYMENT_TAPROOT].nTimeout = Consensus::BIP9Deployment::NO_TIMEOUT;
    }
    // No inherited chainwork, assumed-valid anchors, snapshots, or seeds.
    c.nMinimumChainWork.SetNull();
    c.defaultAssumeValid.SetNull();
    // First four bytes of SHA256("Uminta/Profundus/regtest/network-magic/v1").
    p->pchMessageStart = {0x38, 0xc5, 0xbf, 0x00};
    p->nDefaultPort = 28344; // regtest RPC already reserved at 28343
    p->nPruneAfterHeight = 1000;
    p->m_assumed_blockchain_size = 0;
    p->m_assumed_chain_state_size = 0;
    p->base58Prefixes[PUBKEY_ADDRESS] = {67};
    p->base58Prefixes[SCRIPT_ADDRESS] = {125};
    p->base58Prefixes[SCRIPT_ADDRESS2] = {125}; // one canonical script prefix
    p->base58Prefixes[SECRET_KEY] = {193};
    p->base58Prefixes[EXT_PUBLIC_KEY] = {0x38, 0xc5, 0xbf, 0x01};
    p->base58Prefixes[EXT_SECRET_KEY] = {0x38, 0xc5, 0xbf, 0x02};
    p->bech32_hrp = "umrt";
    p->fDefaultConsistencyChecks = true;
    p->m_is_mockable_chain = true;
    p->chainTxData = {regtest::TIME, 1, 0.0};
    p->m_headers_sync_params = {32, 256};
    return p;
}

std::vector<int> CChainParams::GetAvailableSnapshotHeights() const
{
    std::vector<int> heights;
    heights.reserve(m_assumeutxo_data.size());
    for (const auto& entry : m_assumeutxo_data) heights.push_back(entry.height);
    return heights;
}

std::optional<ChainType> GetNetworkForMagic(const MessageStartChars& magic)
{
    if (xnuva::founding::mainnet_candidate::RELEASE_ENABLED &&
        magic==xnuva::founding::mainnet_candidate::MAGIC) return ChainType::MAIN;
    return std::nullopt;
}
