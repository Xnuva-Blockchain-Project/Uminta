// Copyright (c) 2026 The XNUVA Blockchain Project
// Distributed under the MIT software license.

#ifndef AURZOLA_RECOVERY_H
#define AURZOLA_RECOVERY_H

#include <aurzola/monetary_policy.h>
#include <aurzola/era_recovery_outputs.h>
#include <consensus/params.h>
#include <primitives/transaction.h>
#include <script/script.h>
#include <util/strencodings.h>

namespace aurzola::recovery {

static_assert(era_recovery::OUTPUT_COUNT ==
              monetary::RECOVERY_OUTPUT_COUNT);

static_assert(era_recovery::OUTPUT_VALUE ==
              monetary::RECOVERY_OUTPUT_VALUE);

static_assert(era_recovery::TOTAL_VALUE ==
              monetary::RECOVERY_TOTAL);

inline bool IsActivation(
    int height, const Consensus::Params& params)
{
    return params.nRecoveryActivationHeight >= 0 &&
           height == params.nRecoveryActivationHeight;
}

inline CTxOut ExpectedOutput(std::size_t index)
{
    const auto bytes = ParseHex(
        era_recovery::SCRIPT_PUBKEY_HEX.at(index));

    return CTxOut{
        era_recovery::OUTPUT_VALUE,
        CScript(bytes.begin(), bytes.end())
    };
}

} // namespace aurzola::recovery

#endif // AURZOLA_RECOVERY_H
