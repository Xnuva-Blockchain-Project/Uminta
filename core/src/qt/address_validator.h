// Copyright (c) 2011-present The Bitcoin Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef XNUVA_QT_ADDRESS_VALIDATOR_H
#define XNUVA_QT_ADDRESS_VALIDATOR_H

#include <QValidator>

/** Base58 entry widget validator, checks for valid characters and
 * removes some whitespace.
 */
class AddressEntryValidator : public QValidator
{
    Q_OBJECT

public:
    explicit AddressEntryValidator(QObject *parent);

    State validate(QString &input, int &pos) const override;
};

/** Address widget validator, checks against the selected chain.
 */
class AddressCheckValidator : public QValidator
{
    Q_OBJECT

public:
    explicit AddressCheckValidator(QObject *parent);

    State validate(QString &input, int &pos) const override;
};

// Transitional aliases for old source consumers.
using BitcoinAddressEntryValidator = AddressEntryValidator;
using BitcoinAddressCheckValidator = AddressCheckValidator;

#endif // XNUVA_QT_ADDRESS_VALIDATOR_H
