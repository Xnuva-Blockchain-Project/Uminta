// Aurzola chain-specific subsidy adapter.

#include <aurzola/subsidy.h>
#include <aurzola/monetary_policy.h>
#include <consensus/params.h>

namespace aurzola::monetary {

CAmount GetBlockSubsidy(const int height, const Consensus::Params& params)
{
    return aurzola::monetary::BlockSubsidy(
        height,
        params.nSubsidyHalvingInterval,
        params.nRecoveryActivationHeight);
}

} // namespace aurzola::monetary
