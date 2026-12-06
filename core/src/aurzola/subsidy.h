// Aurzola chain-specific subsidy adapter.
#ifndef AURZOLA_SUBSIDY_H
#define AURZOLA_SUBSIDY_H

#include <consensus/amount.h>

namespace Consensus { struct Params; }

namespace aurzola::monetary {
CAmount GetBlockSubsidy(int height, const Consensus::Params& params);
} // namespace aurzola::monetary

#endif // AURZOLA_SUBSIDY_H
