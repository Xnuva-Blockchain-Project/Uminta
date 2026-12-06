// Copyright (c) 2009-present The Bitcoin Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <qt/test/uritests.h>
#include <qt/currency_units.h>
#include <QIODevice>

#include <qt/address_validator.h>
#include <qt/guiutil.h>
#include <type_traits>
#include <qt/walletmodel.h>

#include <QUrl>

void URITests::uriTests()
{
    SendCoinsRecipient rv;
    QUrl uri;

    // The independent currency URI accepts a valid amount.
    QVERIFY(GUIUtil::parseBitcoinURI(
        QUrl(QString("uminta:175tWpb8K1S7NmH4Zx6rewF9WQrcZv245W?amount=1")),
        &rv));
    QVERIFY(rv.amount == 100000000);

    // Reject another cryptocurrency's URI scheme.
    QVERIFY(!GUIUtil::parseBitcoinURI(
        QUrl(QString("denzuve:175tWpb8K1S7NmH4Zx6rewF9WQrcZv245W?amount=1")),
        nullptr));

    // Reject a former currency scheme even with otherwise valid parameters.
    QVERIFY(!GUIUtil::parseBitcoinURI(
        QUrl(QString("europa:175tWpb8K1S7NmH4Zx6rewF9WQrcZv245W?amount=1")),
        &rv));
    QVERIFY(!GUIUtil::parseBitcoinURI(
        QUrl(QString("aurzola:175tWpb8K1S7NmH4Zx6rewF9WQrcZv245W?amount=1")),
        &rv));

    // Required-parameter validation must be exercised on the valid scheme.
    QVERIFY(!GUIUtil::parseBitcoinURI(
        QUrl(QString("uminta:175tWpb8K1S7NmH4Zx6rewF9WQrcZv245W?req-unknown=1")),
        &rv));

    QVERIFY(!GUIUtil::parseBitcoinURI(QUrl(QString("bitcoin:175tWpb8K1S7NmH4Zx6rewF9WQrcZv245W?amount=1")), nullptr));
    uri.setUrl(QString("uminta:175tWpb8K1S7NmH4Zx6rewF9WQrcZv245W?req-dontexist="));
    QVERIFY(!GUIUtil::parseBitcoinURI(uri, &rv));

    uri.setUrl(QString("uminta:175tWpb8K1S7NmH4Zx6rewF9WQrcZv245W?dontexist="));
    QVERIFY(GUIUtil::parseBitcoinURI(uri, &rv));
    QVERIFY(rv.address == QString("175tWpb8K1S7NmH4Zx6rewF9WQrcZv245W"));
    QVERIFY(rv.label == QString());
    QVERIFY(rv.amount == 0);

    uri.setUrl(QString("uminta:175tWpb8K1S7NmH4Zx6rewF9WQrcZv245W?label=Wikipedia Example Address"));
    QVERIFY(GUIUtil::parseBitcoinURI(uri, &rv));
    QVERIFY(rv.address == QString("175tWpb8K1S7NmH4Zx6rewF9WQrcZv245W"));
    QVERIFY(rv.label == QString("Wikipedia Example Address"));
    QVERIFY(rv.amount == 0);

    uri.setUrl(QString("uminta:175tWpb8K1S7NmH4Zx6rewF9WQrcZv245W?amount=0.001"));
    QVERIFY(GUIUtil::parseBitcoinURI(uri, &rv));
    QVERIFY(rv.address == QString("175tWpb8K1S7NmH4Zx6rewF9WQrcZv245W"));
    QVERIFY(rv.label == QString());
    QVERIFY(rv.amount == 100000);

    uri.setUrl(QString("uminta:175tWpb8K1S7NmH4Zx6rewF9WQrcZv245W?amount=1.001"));
    QVERIFY(GUIUtil::parseBitcoinURI(uri, &rv));
    QVERIFY(rv.address == QString("175tWpb8K1S7NmH4Zx6rewF9WQrcZv245W"));
    QVERIFY(rv.label == QString());
    QVERIFY(rv.amount == 100100000);

    uri.setUrl(QString("uminta:175tWpb8K1S7NmH4Zx6rewF9WQrcZv245W?amount=100&label=Wikipedia Example"));
    QVERIFY(GUIUtil::parseBitcoinURI(uri, &rv));
    QVERIFY(rv.address == QString("175tWpb8K1S7NmH4Zx6rewF9WQrcZv245W"));
    QVERIFY(rv.amount == 10000000000LL);
    QVERIFY(rv.label == QString("Wikipedia Example"));

    uri.setUrl(QString("uminta:175tWpb8K1S7NmH4Zx6rewF9WQrcZv245W?message=Wikipedia Example Address"));
    QVERIFY(GUIUtil::parseBitcoinURI(uri, &rv));
    QVERIFY(rv.address == QString("175tWpb8K1S7NmH4Zx6rewF9WQrcZv245W"));
    QVERIFY(rv.label == QString());

    QVERIFY(GUIUtil::parseBitcoinURI("uminta:175tWpb8K1S7NmH4Zx6rewF9WQrcZv245W?message=Wikipedia Example Address", &rv));
    QVERIFY(rv.address == QString("175tWpb8K1S7NmH4Zx6rewF9WQrcZv245W"));
    QVERIFY(rv.label == QString());

    uri.setUrl(QString("uminta:175tWpb8K1S7NmH4Zx6rewF9WQrcZv245W?req-message=Wikipedia Example Address"));
    QVERIFY(GUIUtil::parseBitcoinURI(uri, &rv));

    // Commas in amounts are not allowed.
    uri.setUrl(QString("uminta:175tWpb8K1S7NmH4Zx6rewF9WQrcZv245W?amount=1,000&label=Wikipedia Example"));
    QVERIFY(!GUIUtil::parseBitcoinURI(uri, &rv));

    uri.setUrl(QString("uminta:175tWpb8K1S7NmH4Zx6rewF9WQrcZv245W?amount=1,000.0&label=Wikipedia Example"));
    QVERIFY(!GUIUtil::parseBitcoinURI(uri, &rv));

    // There are two amount specifications. The last value wins.
    uri.setUrl(QString("uminta:175tWpb8K1S7NmH4Zx6rewF9WQrcZv245W?amount=100&amount=200&label=Wikipedia Example"));
    QVERIFY(GUIUtil::parseBitcoinURI(uri, &rv));
    QVERIFY(rv.address == QString("175tWpb8K1S7NmH4Zx6rewF9WQrcZv245W"));
    QVERIFY(rv.amount == 20000000000LL);
    QVERIFY(rv.label == QString("Wikipedia Example"));

    // The first amount value is correct. However, the second amount value is not valid. Hence, the URI is not valid.
    uri.setUrl(QString("uminta:175tWpb8K1S7NmH4Zx6rewF9WQrcZv245W?amount=100&amount=1,000&label=Wikipedia Example"));
    QVERIFY(!GUIUtil::parseBitcoinURI(uri, &rv));

    // Test label containing a question mark ('?').
    uri.setUrl(QString("uminta:175tWpb8K1S7NmH4Zx6rewF9WQrcZv245W?amount=100&label=?"));
    QVERIFY(GUIUtil::parseBitcoinURI(uri, &rv));
    QVERIFY(rv.address == QString("175tWpb8K1S7NmH4Zx6rewF9WQrcZv245W"));
    QVERIFY(rv.amount == 10000000000LL);
    QVERIFY(rv.label == QString("?"));

    // Escape sequences are not supported.
    uri.setUrl(QString("uminta:175tWpb8K1S7NmH4Zx6rewF9WQrcZv245W?amount=100&label=%3F"));
    QVERIFY(GUIUtil::parseBitcoinURI(uri, &rv));
    QVERIFY(rv.address == QString("175tWpb8K1S7NmH4Zx6rewF9WQrcZv245W"));
    QVERIFY(rv.amount == 10000000000LL);
    QVERIFY(rv.label == QString("%3F"));
}

void URITests::addressValidatorIdentity()
{
    static_assert(std::is_same_v<AddressEntryValidator, BitcoinAddressEntryValidator>);
    static_assert(std::is_same_v<AddressCheckValidator, BitcoinAddressCheckValidator>);
    AddressEntryValidator entry(nullptr);
    AddressCheckValidator check(nullptr);
    QCOMPARE(QString::fromLatin1(entry.metaObject()->className()), QStringLiteral("AddressEntryValidator"));
    QCOMPARE(QString::fromLatin1(check.metaObject()->className()), QStringLiteral("AddressCheckValidator"));
    int pos{0};
    QString input;
    QCOMPARE(entry.validate(input, pos), QValidator::Intermediate);
    input = QStringLiteral(" 123 ");
    QCOMPARE(entry.validate(input, pos), QValidator::Acceptable);
    QCOMPARE(input, QStringLiteral("123"));
    input = QStringLiteral("I");
    QCOMPARE(entry.validate(input, pos), QValidator::Invalid);
    QCOMPARE(check.validate(input, pos), QValidator::Invalid);
}

void URITests::denominationIdentity()
{
    using Unit = CurrencyUnit;
    QCOMPARE(CurrencyUnits::longName(Unit::BTC), QString("UMTA"));
    QCOMPARE(CurrencyUnits::longName(Unit::mBTC), QString("mUMTA"));
    QCOMPARE(CurrencyUnits::shortName(Unit::uBTC), QString::fromUtf8("µUMTA"));
    QCOMPARE(CurrencyUnits::longName(Unit::SAT), QString("Prince"));
    QCOMPARE(CurrencyUnits::description(Unit::BTC), QString("Uminta"));
    const auto units = CurrencyUnits::availableUnits();
    QCOMPARE(units.size(), qsizetype(4));
    const qint64 factors[] = {100000000, 100000, 100, 1};
    const int decimals[] = {8, 5, 2, 0};
    for (int i = 0; i < 4; ++i) {
        QCOMPARE(CurrencyUnits::factor(units[i]), factors[i]);
        QCOMPARE(CurrencyUnits::decimals(units[i]), decimals[i]);
        QByteArray bytes;
        {
            QDataStream out(&bytes, QIODevice::WriteOnly);
            out << units[i];
            QCOMPARE(out.status(), QDataStream::Ok);
        }
        QCOMPARE(bytes.size(), qsizetype(1));
        QCOMPARE(static_cast<unsigned char>(bytes.at(0)), static_cast<unsigned char>(i));
        Unit restored = Unit::BTC;
        QDataStream in(bytes);
        in >> restored;
        QCOMPARE(in.status(), QDataStream::Ok);
        QCOMPARE(restored, units[i]);
    }
}
