// SPDX-License-Identifier: MIT
// Offline native parameter qualification. Does not start a node or solve genesis.
#include <kernel/chainparams.h>
#include <kernel/founding_genesis_proof.h>
#include <consensus/founding_monetary_policy.h>
#include <consensus/pow/pow_algorithm.h>
#include <arith_uint256.h>
#include <iostream>
#include <stdexcept>

int main()
{
    using namespace xnuva::founding;
    using namespace xnuva::consensus_pow;
    try {
        const auto p = CChainParams::RegTestForQualification();
        const auto& c = p->GetConsensus();
        const auto require = [](bool pass, const char* what) {
            if (!pass) throw std::runtime_error(what);
        };
        require(p->GetChainType() == ChainType::REGTEST && p->IsMockableChain(), "regtest identity");
        require(MatchesRegtestGenesis(p->GenesisBlock()) &&
                c.hashGenesisBlock == uint256{regtest::BLOCK_ID}, "native genesis binding");
        require(c.nPowTargetSpacing == TARGET_BLOCK_SECONDS &&
                c.randomx_seed_epoch_length == RANDOMX_SEED_EPOCH_BLOCKS &&
                c.randomx_activation_height == 1 && c.fPowNoRetargeting, "consensus parameters");
        require(UintToArith256(c.powLimit).GetCompact() == regtest::BITS, "target binding");
        require(p->MessageStart() == MessageStartChars{0x38,0xc5,0xbf,0x00} &&
                p->GetDefaultPort() == 28344 && p->Bech32HRP() == "umrt", "candidate network identity");
        require(p->DNSSeeds().empty() && p->FixedSeeds().empty() &&
                p->GetAvailableSnapshotHeights().empty() && c.nMinimumChainWork.IsNull() &&
                c.defaultAssumeValid.IsNull(), "no donor anchors");
        require(p->Base58Prefix(CChainParams::PUBKEY_ADDRESS) == std::vector<unsigned char>{67} &&
                p->Base58Prefix(CChainParams::SCRIPT_ADDRESS) == std::vector<unsigned char>{125} &&
                p->Base58Prefix(CChainParams::SCRIPT_ADDRESS2) == p->Base58Prefix(CChainParams::SCRIPT_ADDRESS) &&
                p->Base58Prefix(CChainParams::SECRET_KEY) == std::vector<unsigned char>{193}, "address prefixes");
        for (int height : {1, 2048, 2049, 4096, 4097}) {
            require(SelectPoWAlgorithm(height, c) == PoWAlgorithm::RandomX, "positive-height RandomX");
            require(RandomXSeedHeight(height, c) == ((height - 1) / 2048) * 2048, "seed epoch boundary");
        }
        for (const auto chain : {ChainType::MAIN, ChainType::REGTEST, ChainType::TESTNET, ChainType::TESTNET4, ChainType::SIGNET}) {
            bool held = false;
            try {
                switch (chain) {
                    case ChainType::MAIN: (void)CChainParams::Main(); break;
                    case ChainType::REGTEST: (void)CChainParams::RegTest({}); break;
                    case ChainType::TESTNET: (void)CChainParams::TestNet(); break;
                    case ChainType::TESTNET4: (void)CChainParams::TestNet4(); break;
                    case ChainType::SIGNET: (void)CChainParams::SigNet({}); break;
                }
            } catch (const std::runtime_error&) { held = true; }
            require(held, "ordinary network startup hold");
        }
        require(!GetNetworkForMagic(p->MessageStart()), "network magic must stay inactive");
        std::cout << "PASS: independent native regtest candidate parameters, RandomX seed boundaries and startup holds\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "FAIL: " << e.what() << '\n';
        return 1;
    }
}
