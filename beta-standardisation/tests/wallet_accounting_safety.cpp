// SPDX-License-Identifier: MIT
#include <consensus/amount_arithmetic.h>
#include <wallet/accounting_safety.h>
#include <cassert>
#include <cstdint>
#include <limits>
#include <memory>
#include <vector>

struct Output { int value; };
struct Transaction { std::vector<Output> vout; };
struct WalletTx { std::shared_ptr<const Transaction> tx; };

int main()
{
    using wallet::accounting::FindParentOutput;
    using xnuva::amount::CheckedAdd;
    using xnuva::amount::AtomicAmount;
    constexpr auto max = std::numeric_limits<AtomicAmount>::max();

    const WalletTx parent{std::make_shared<const Transaction>(Transaction{{{3}, {5}}})};
    const WalletTx empty{std::make_shared<const Transaction>()};
    const WalletTx missing{};
    assert(!FindParentOutput(static_cast<const WalletTx*>(nullptr), 0U));
    assert(!FindParentOutput(&missing, 0U));
    assert(!FindParentOutput(&empty, 0U));
    assert(FindParentOutput(&parent, 0U) == &parent.tx->vout[0]);
    assert(FindParentOutput(&parent, 1U) == &parent.tx->vout[1]);
    assert(!FindParentOutput(&parent, 2U));
    assert(!FindParentOutput(&parent, std::numeric_limits<std::uint32_t>::max()));

    assert(CheckedAdd(0, 0, 0) == 0);
    assert(CheckedAdd(6, 4, 10) == 10);
    assert(!CheckedAdd(6, 5, 10));
    assert(!CheckedAdd(-1, 1, 10));
    assert(!CheckedAdd(1, -1, 10));
    assert(!CheckedAdd(11, 0, 10));
    assert(!CheckedAdd(0, 11, 10));
    assert(CheckedAdd(max - 1, 1, max) == max);
    assert(!CheckedAdd(max, 1, max));
    assert(!CheckedAdd(max, max, max));
}
