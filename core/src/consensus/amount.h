// Copyright (c) 2009-2010 Satoshi Nakamoto
// Copyright (c) 2009-present The Bitcoin Core developers
// TAO Revival migration draft: UNTESTED / DO NOT RELEASE
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_CONSENSUS_AMOUNT_H
#define BITCOIN_CONSENSUS_AMOUNT_H

#include <consensus/amount_arithmetic.h>
#include <consensus/founding_monetary_policy.h>
#include <cstdint>

/** Signed amount in atomic units (can be negative). */
using CAmount = xnuva::amount::AtomicAmount;

/** The amount of Prince in one UMTA. */
static constexpr CAmount COIN = xnuva::founding::ATOMS_PER_UNIT;

/** No amount larger than this (in satoshi) is valid.
 *
 * Note that this constant is *not* the total money supply, which in Bitcoin
 * currently happens to be less than 21,000,000 BTC for various reasons, but
 * rather a sanity check. As this sanity check is used by consensus-critical
 * validation code, the exact value of the MAX_MONEY constant is consensus
 * critical; in unusual circumstances like a(nother) overflow bug that allowed
 * for the creation of coins out of thin air modification could lead to a fork.
 * */
static constexpr CAmount MAX_MONEY = xnuva::founding::MAX_LIFETIME_ATOMS;
inline bool MoneyRange(const CAmount& nValue) { return xnuva::amount::InRange(nValue, MAX_MONEY); }

#endif // BITCOIN_CONSENSUS_AMOUNT_H
