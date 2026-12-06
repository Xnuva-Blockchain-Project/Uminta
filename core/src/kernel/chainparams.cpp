// Copyright (c) 2009-present The Bitcoin Core developers
// Copyright (c) 2026 The XNUVA Blockchain Project
// Distributed under the MIT software license, see COPYING.
// Founding isolation hold: no legacy network can be constructed by Uminta.
#include <kernel/chainparams.h>
#include <stdexcept>

namespace {
[[noreturn]] void FoundingHold()
{
    throw std::runtime_error("Uminta founding hold: independent genesis and native consensus are not yet qualified");
}
}

std::unique_ptr<const CChainParams> CChainParams::Main() { FoundingHold(); }
std::unique_ptr<const CChainParams> CChainParams::TestNet() { FoundingHold(); }
std::unique_ptr<const CChainParams> CChainParams::TestNet4() { FoundingHold(); }
std::unique_ptr<const CChainParams> CChainParams::SigNet(const SigNetOptions&) { FoundingHold(); }
std::unique_ptr<const CChainParams> CChainParams::RegTest(const RegTestOptions&) { FoundingHold(); }

std::vector<int> CChainParams::GetAvailableSnapshotHeights() const
{
    std::vector<int> heights;
    heights.reserve(m_assumeutxo_data.size());
    for (const auto& entry : m_assumeutxo_data) heights.push_back(entry.height);
    return heights;
}

std::optional<ChainType> GetNetworkForMagic(const MessageStartChars&)
{
    // No network is active at this commit. Never recognise a legacy magic.
    return std::nullopt;
}
