// SPDX-License-Identifier: MIT
#pragma once

namespace wallet::accounting {
// Caller holds the wallet lock and guarantees the wallet transaction's
// lifetime. Unknown or malformed outpoints must not establish ownership
// or trust. Do not retain the returned pointer outside that lifetime.
template <typename WalletTx, typename OutputIndex>
const auto* FindParentOutput(const WalletTx* parent, OutputIndex index)
{
    return parent && parent->tx && index < parent->tx->vout.size()
        ? &parent->tx->vout[index] : nullptr;
}
} // namespace wallet::accounting
