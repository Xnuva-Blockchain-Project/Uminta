// SPDX-License-Identifier: MIT
// Retained compatibility entry point for inherited donor callers.
// No legacy monetary policy may authorise issuance in Uminta.
#include <aurzola/subsidy.h>
#include <stdexcept>

namespace aurzola::monetary {
CAmount GetBlockSubsidy(int height, const Consensus::Params&)
{
    if (height == 0) return 0;
    throw std::runtime_error("Uminta founding hold: native reward authorisation incomplete");
}
}
