// Copyright (c) 2009-2010 Satoshi Nakamoto
// Copyright (c) 2009-present The Bitcoin Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <util/moneystr.h>

#include <consensus/amount.h>
#include <consensus/amount_decimal.h>
#include <util/string.h>

using util::ContainsNoNUL;
using util::TrimString;

std::string FormatMoney(const CAmount n)
{
    static_assert(COIN == xnuva::amount::DecimalScale(8));
    return xnuva::amount::FormatDecimal(n, 8, 2);
}

std::optional<CAmount> ParseMoney(const std::string& money_string)
{
    if (!ContainsNoNUL(money_string)) return std::nullopt;
    return xnuva::amount::ParseDecimal(TrimString(money_string), 8,
                                       MAX_MONEY, 10, true);
}
