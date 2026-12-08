// Uminta foundation network configuration.
// UNTESTED / DO NOT RELEASE.

#include <chainparamsbase.h>
#include <common/args.h>
#include <util/chaintype.h>

#include <cassert>
#include <memory>
#include <stdexcept>

void SetupChainParamsBaseOptions(ArgsManager& argsman)
{
    argsman.AddArg("-chain=<chain>",
                   "Select Uminta main or isolated regtest chain (founding startup hold).",
                   ArgsManager::ALLOW_ANY, OptionsCategory::CHAINPARAMS);
    argsman.AddArg("-umintacustodysetup","Offline genesis-only mainnet development wallet setup; use a separate datadir",ArgsManager::ALLOW_ANY | ArgsManager::DEBUG_ONLY,OptionsCategory::CHAINPARAMS);
    argsman.AddArg("-umintapeerqualification","Explicit loopback-only multi-node qualification (never mainnet)", ArgsManager::ALLOW_ANY | ArgsManager::DEBUG_ONLY, OptionsCategory::CHAINPARAMS);
    argsman.AddArg("-umintaqualification", "Explicit isolated Uminta operational regtest candidate (never mainnet)",
                   ArgsManager::ALLOW_ANY | ArgsManager::DEBUG_ONLY, OptionsCategory::CHAINPARAMS);
}

static std::unique_ptr<CBaseChainParams> globalChainBaseParams;

const CBaseChainParams& BaseParams()
{
    assert(globalChainBaseParams);
    return *globalChainBaseParams;
}

std::unique_ptr<CBaseChainParams> CreateBaseChainParams(const ChainType chain)
{
    if (chain == ChainType::MAIN) {
        return std::make_unique<CBaseChainParams>("", 28341);
    }
    if (chain == ChainType::REGTEST) {
        return std::make_unique<CBaseChainParams>("regtest", 28343);
    }
    throw std::runtime_error("Unsupported Uminta network");
}

void SelectBaseParams(const ChainType chain)
{
    globalChainBaseParams = CreateBaseChainParams(chain);
    gArgs.SelectConfigNetwork(ChainTypeToString(chain));
}
