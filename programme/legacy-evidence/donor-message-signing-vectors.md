# Historical donor message-signing vectors

Preserved from core/src/test/util_tests.cpp at d4559e258b221978ab049fda1dd2e78cb5c4fcaf. Historical evidence only, not an Uminta test or production wallet key. Original file copyright and MIT notice retained below.

```cpp
// Copyright (c) 2011-present The Bitcoin Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

BOOST_AUTO_TEST_CASE(message_sign)
{
    const std::array<unsigned char, 32> privkey_bytes = {
        // just some random data
        // derived address from this private key: EkgwRwmmZx2M9EtsxZ78Qktf89PQHb8cbY
        0xD9, 0x7F, 0x51, 0x08, 0xF1, 0x1C, 0xDA, 0x6E,
        0xEE, 0xBA, 0xAA, 0x42, 0x0F, 0xEF, 0x07, 0x26,
        0xB1, 0xF8, 0x98, 0x06, 0x0B, 0x98, 0x48, 0x9F,
        0xA3, 0x09, 0x84, 0x63, 0xC0, 0x03, 0x28, 0x66
    };

    const std::string message = "Trust no one";

    const std::string expected_signature =
        "H7pEojkv1KS5p/ks7NVGusECARR4lmtpqYeWjOTyOeevejKJAltHf7vbhFdQVA/wmY82eFghn/sm4Ky++gMjzSM=";

    CKey privkey;
    std::string generated_signature;

    BOOST_REQUIRE_MESSAGE(!privkey.IsValid(),
        "Confirm the private key is invalid");

    BOOST_CHECK_MESSAGE(!MessageSign(privkey, message, generated_signature),
        "Sign with an invalid private key");

    privkey.Set(privkey_bytes.begin(), privkey_bytes.end(), true);

    BOOST_REQUIRE_MESSAGE(privkey.IsValid(),
        "Confirm the private key is valid");

    BOOST_CHECK_MESSAGE(MessageSign(privkey, message, generated_signature),
        "Sign with a valid private key");

    BOOST_CHECK_EQUAL(expected_signature, generated_signature);
}

BOOST_AUTO_TEST_CASE(message_verify)
{
    BOOST_CHECK_EQUAL(
        MessageVerify(
            "invalid address",
            "signature should be irrelevant",
            "message too"),
        MessageVerificationResult::ERR_INVALID_ADDRESS);

    BOOST_CHECK_EQUAL(
        MessageVerify(
            "3B5fQsEXEaV8v6U3ejYc8XaKXAkyQj2MjV",
            "signature should be irrelevant",
            "message too"),
        MessageVerificationResult::ERR_ADDRESS_NO_KEY);

    BOOST_CHECK_EQUAL(
        MessageVerify(
            "F1L6fWUmDNvDaC89tktchV5J8uEzvhJJPN",
            "invalid signature, not in base64 encoding",
            "message should be irrelevant"),
        MessageVerificationResult::ERR_MALFORMED_SIGNATURE);

    BOOST_CHECK_EQUAL(
        MessageVerify(
            "F1L6fWUmDNvDaC89tktchV5J8uEzvhJJPN",
            "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA=",
            "message should be irrelevant"),
        MessageVerificationResult::ERR_PUBKEY_NOT_RECOVERED);

    BOOST_CHECK_EQUAL(
        MessageVerify(
            "EkgwRwmmZx2M9EtsxZ78Qktf89PQHb8cbY",
            "H7pEojkv1KS5p/ks7NVGusECARR4lmtpqYeWjOTyOeevejKJAltHf7vbhFdQVA/wmY82eFghn/sm4Ky++gMjzSM=",
            "I never signed this"),
        MessageVerificationResult::ERR_NOT_SIGNED);

    BOOST_CHECK_EQUAL(
        MessageVerify(
            "EkgwRwmmZx2M9EtsxZ78Qktf89PQHb8cbY",
            "H7pEojkv1KS5p/ks7NVGusECARR4lmtpqYeWjOTyOeevejKJAltHf7vbhFdQVA/wmY82eFghn/sm4Ky++gMjzSM=",
            "Trust no one"),
        MessageVerificationResult::OK);

    BOOST_CHECK_EQUAL(
        MessageVerify(
            "EgW84V3VxHGpBYMt36Sns7fHrvEknFqiK2",
            "IIcaIENoYW5jZWxsb3Igb24gYnJpbmsgb2Ygc2Vjb25kIGJhaWxvdXQgZm9yIGJhbmtzIAaHRtbCeDZINyavx14=",
            "Trust me"),
        MessageVerificationResult::ERR_NOT_SIGNED);
}

BOOST_AUTO_TEST_CASE(denzuve_historical_message_domain)
{
    BOOST_CHECK_EQUAL(
        MESSAGE_MAGIC,
        "Europa Signed Message:\n");

    BOOST_CHECK_EQUAL(
        MessageVerify(
            "EkgwRwmmZx2M9EtsxZ78Qktf89PQHb8cbY",
            "H7pEojkv1KS5p/ks7NVGusECARR4lmtpqYeWjOTyOeevejKJAltHf7vbhFdQVA/wmY82eFghn/sm4Ky++gMjzSM=",
            "Trust no one"),
        MessageVerificationResult::OK);

    BOOST_CHECK_EQUAL(
        MessageVerify(
            "EkgwRwmmZx2M9EtsxZ78Qktf89PQHb8cbY",
            "IPojfrX2dfPnH26UegfbGQQLrdK844DlHq5157/P6h57WyuS/Qsl+h/WSVGDF4MUi4rWSswW38oimDYfNNUBUOk=",
            "Trust no one"),
        MessageVerificationResult::ERR_NOT_SIGNED);

    BOOST_CHECK_EQUAL(
        MessageVerify(
            "15CRxFdyRpGZLW9w8HnHvVduizdL5jKNbs",
            "H7pEojkv1KS5p/ks7NVGusECARR4lmtpqYeWjOTyOeevejKJAltHf7vbhFdQVA/wmY82eFghn/sm4Ky++gMjzSM=",
            "Trust no one"),
        MessageVerificationResult::ERR_INVALID_ADDRESS);
}

```
