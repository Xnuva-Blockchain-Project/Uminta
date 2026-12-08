// Uminta foundation network configuration.
// UNTESTED / DO NOT RELEASE.

#include <chainparams.h>
#include <chainparamsbase.h>
#include <common/args.h>
#include <util/chaintype.h>

#include <cassert>
#include <memory>
#include <stdexcept>

static std::unique_ptr<const CChainParams> globalChainParams;

const CChainParams& Params()
{
    assert(globalChainParams);
    return *globalChainParams;
}

std::unique_ptr<const CChainParams> CreateChainParams(const ArgsManager& args, const ChainType chain)
{
    if (args.GetBoolArg("-umintacustodysetup",false)) {
        if (chain!=ChainType::MAIN || args.GetBoolArg("-umintaqualification",false) ||
            args.GetBoolArg("-umintapeerqualification",false))
            throw std::runtime_error("Custody setup requires isolated mainnet identity only");
        return CChainParams::MainnetCustodySetup();
    }
    if (chain == ChainType::MAIN) return CChainParams::Main();
    if (chain == ChainType::REGTEST) {
        if (args.GetBoolArg("-umintaqualification", false)) return CChainParams::RegTestForQualification(true);
        return CChainParams::RegTest({});
    }
    throw std::runtime_error(
        "Uminta founding stage: network unavailable until independent genesis and consensus are qualified");
}

void SelectParams(const ChainType chain)
{
    SelectBaseParams(chain);
    globalChainParams = CreateChainParams(gArgs, chain);
}
