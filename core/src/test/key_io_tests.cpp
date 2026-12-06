// Copyright (c) 2011-present The Bitcoin Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <test/data/key_io_invalid.json.h>
#include <test/data/key_io_valid.json.h>

#include <key.h>
#include <key_io.h>
#include <script/script.h>
#include <test/util/json.h>
#include <test/util/setup_common.h>
#include <univalue.h>
#include <util/chaintype.h>
#include <util/strencodings.h>

#include <boost/test/unit_test.hpp>

#include <algorithm>
#include <stdexcept>

BOOST_FIXTURE_TEST_SUITE(key_io_tests, BasicTestingSetup)

// Goal: check that parsed keys match test payload
BOOST_AUTO_TEST_CASE(key_io_valid_parse)
{
    UniValue tests = read_json(json_tests::key_io_valid);
    CKey privkey;
    CTxDestination destination;
    SelectParams(ChainType::MAIN);

    for (unsigned int idx = 0; idx < tests.size(); idx++) {
        const UniValue& test = tests[idx];
        std::string strTest = test.write();
        if (test.size() < 3) { // Allow for extra stuff (useful for comments)
            BOOST_ERROR("Bad test: " << strTest);
            continue;
        }
        std::string exp_base58string = test[0].get_str();
        const std::vector<std::byte> exp_payload{ParseHex<std::byte>(test[1].get_str())};
        const UniValue &metadata = test[2].get_obj();
        bool isPrivkey = metadata.find_value("isPrivkey").get_bool();
        const auto chain = ChainTypeFromString(
            metadata.find_value("chain").get_str());
        BOOST_REQUIRE(chain.has_value());

        // Preserve inherited unsupported-network vectors.
        // Their network selection must fail explicitly.
        if (*chain != ChainType::MAIN &&
            *chain != ChainType::REGTEST) {
            BOOST_CHECK_THROW(
                SelectParams(*chain),
                std::runtime_error);
            SelectParams(ChainType::MAIN);
            continue;
        }

        SelectParams(*chain);
        bool try_case_flip = metadata.find_value("tryCaseFlip").isNull() ? false : metadata.find_value("tryCaseFlip").get_bool();
        // Denzuve deliberately retains Base58-only addresses.
        // Inherited witness-address vectors must be rejected.
        const bool witness_v0 =
            try_case_flip &&
            !exp_payload.empty() &&
            exp_payload.front() == std::byte{0};

        if (try_case_flip && !witness_v0) {
            BOOST_REQUIRE(!isPrivkey);

            BOOST_CHECK_MESSAGE(
                !IsValidDestination(
                    DecodeDestination(exp_base58string)),
                "Witness address unexpectedly accepted:" + strTest);

            BOOST_CHECK_MESSAGE(
                !DecodeSecret(exp_base58string).IsValid(),
                "Witness address accepted as private key:" + strTest);

            for (char& c : exp_base58string) {
                if (c >= 'a' && c <= 'z') {
                    c = (c - 'a') + 'A';
                } else if (c >= 'A' && c <= 'Z') {
                    c = (c - 'A') + 'a';
                }
            }

            BOOST_CHECK_MESSAGE(
                !IsValidDestination(
                    DecodeDestination(exp_base58string)),
                "Case-flipped witness address accepted:" + strTest);

            continue;
        }

        if (isPrivkey) {
            bool isCompressed = metadata.find_value("isCompressed").get_bool();
            // Must be valid private key
            privkey = DecodeSecret(exp_base58string);
            BOOST_CHECK_MESSAGE(privkey.IsValid(), "!IsValid:" + strTest);
            BOOST_CHECK_MESSAGE(privkey.IsCompressed() == isCompressed, "compressed mismatch:" + strTest);
            BOOST_CHECK_MESSAGE(std::ranges::equal(privkey, exp_payload), "key mismatch:" + strTest);

            // Private key must be invalid public key
            destination = DecodeDestination(exp_base58string);
            BOOST_CHECK_MESSAGE(!IsValidDestination(destination), "IsValid privkey as pubkey:" + strTest);
        } else {
            // Must be valid public key
            destination = DecodeDestination(exp_base58string);
            CScript script = GetScriptForDestination(destination);
            BOOST_CHECK_MESSAGE(IsValidDestination(destination), "!IsValid:" + strTest);
            BOOST_CHECK_EQUAL(HexStr(script), HexStr(exp_payload));

            // Try flipped case version
            for (char& c : exp_base58string) {
                if (c >= 'a' && c <= 'z') {
                    c = (c - 'a') + 'A';
                } else if (c >= 'A' && c <= 'Z') {
                    c = (c - 'A') + 'a';
                }
            }
            destination = DecodeDestination(exp_base58string);
            BOOST_CHECK_MESSAGE(IsValidDestination(destination) == try_case_flip, "!IsValid case flipped:" + strTest);
            if (IsValidDestination(destination)) {
                script = GetScriptForDestination(destination);
                BOOST_CHECK_EQUAL(HexStr(script), HexStr(exp_payload));
            }

            // Public key must be invalid private key
            privkey = DecodeSecret(exp_base58string);
            BOOST_CHECK_MESSAGE(!privkey.IsValid(), "IsValid pubkey as privkey:" + strTest);
        }
    }
    SelectParams(ChainType::MAIN);
}

// Goal: check that generated keys match test vectors
BOOST_AUTO_TEST_CASE(key_io_valid_gen)
{
    UniValue tests = read_json(json_tests::key_io_valid);

    for (unsigned int idx = 0; idx < tests.size(); idx++) {
        const UniValue& test = tests[idx];
        std::string strTest = test.write();
        if (test.size() < 3) // Allow for extra stuff (useful for comments)
        {
            BOOST_ERROR("Bad test: " << strTest);
            continue;
        }
        std::string exp_base58string = test[0].get_str();
        std::vector<unsigned char> exp_payload = ParseHex(test[1].get_str());
        const UniValue &metadata = test[2].get_obj();
        bool isPrivkey = metadata.find_value("isPrivkey").get_bool();
        const auto chain = ChainTypeFromString(
            metadata.find_value("chain").get_str());
        BOOST_REQUIRE(chain.has_value());

        // Preserve inherited unsupported-network vectors.
        // Their network selection must fail explicitly.
        if (*chain != ChainType::MAIN &&
            *chain != ChainType::REGTEST) {
            BOOST_CHECK_THROW(
                SelectParams(*chain),
                std::runtime_error);
            SelectParams(ChainType::MAIN);
            continue;
        }

        SelectParams(*chain);
        const bool witness_address =
            !metadata.find_value("tryCaseFlip").isNull() &&
            metadata.find_value("tryCaseFlip").get_bool();

        const bool witness_v0 =
            witness_address &&
            !exp_payload.empty() &&
            exp_payload.front() == 0;

        if (witness_address && !witness_v0) {
            BOOST_REQUIRE(!isPrivkey);

            const CScript script(
                exp_payload.begin(),
                exp_payload.end());

            CTxDestination dest;

            // Script recognition is distinct from permission
            // to create a witness address.
            BOOST_REQUIRE_MESSAGE(
                ExtractDestination(script, dest),
                "Witness script extraction failed:" + strTest);

            BOOST_CHECK_MESSAGE(
                EncodeDestination(dest).empty(),
                "Witness address unexpectedly generated:" + strTest);

            BOOST_CHECK_MESSAGE(
                GetScriptForDestination(dest) == script,
                "Witness script round trip changed:" + strTest);

            continue;
        }

        if (isPrivkey) {
            bool isCompressed = metadata.find_value("isCompressed").get_bool();
            CKey key;
            key.Set(exp_payload.begin(), exp_payload.end(), isCompressed);
            assert(key.IsValid());
            BOOST_CHECK_MESSAGE(EncodeSecret(key) == exp_base58string, "result mismatch: " + strTest);
        } else {
            CTxDestination dest;
            CScript exp_script(exp_payload.begin(), exp_payload.end());
            BOOST_CHECK(ExtractDestination(exp_script, dest));
            std::string address = EncodeDestination(dest);

            BOOST_CHECK_EQUAL(address, exp_base58string);
        }
    }

    SelectParams(ChainType::MAIN);
}


// Goal: check that base58 parsing code is robust against a variety of corrupted data
BOOST_AUTO_TEST_CASE(key_io_invalid)
{
    UniValue tests = read_json(json_tests::key_io_invalid); // Negative testcases
    CKey privkey;
    CTxDestination destination;

    for (unsigned int idx = 0; idx < tests.size(); idx++) {
        const UniValue& test = tests[idx];
        std::string strTest = test.write();
        if (test.size() < 1) // Allow for extra stuff (useful for comments)
        {
            BOOST_ERROR("Bad test: " << strTest);
            continue;
        }
        std::string exp_base58string = test[0].get_str();

        // must be invalid as public and as private key
        for (const auto& chain : {ChainType::MAIN, ChainType::REGTEST}) {
            SelectParams(chain);
            destination = DecodeDestination(exp_base58string);
            BOOST_CHECK_MESSAGE(!IsValidDestination(destination), "IsValid pubkey in mainnet:" + strTest);
            privkey = DecodeSecret(exp_base58string);
            BOOST_CHECK_MESSAGE(!privkey.IsValid(), "IsValid privkey in mainnet:" + strTest);
        }
    }
    SelectParams(ChainType::MAIN);
}

BOOST_AUTO_TEST_CASE(denzuve_foreign_base58_rejection)
{
    for (const auto chain : {ChainType::MAIN, ChainType::REGTEST}) {
        SelectParams(chain);
        BOOST_CHECK(!IsValidDestination(DecodeDestination("1FsSia9rv4NeEwvJ2GvXrX7LyxYspbN2mo")));
        BOOST_CHECK(!DecodeSecret("5JuW2AMDYu4xVwRG9DZW18VbzQrGcd5RCgb99sS6ehJsNQXu5b9").IsValid());
        BOOST_CHECK(!DecodeSecret("L5nJeqKmpHp4P7F8ZYyjwc5a7P4d8EabuGAzfGJk7yC1BJyzNaEd").IsValid());
        BOOST_CHECK(!IsValidDestination(DecodeDestination("1FjL87pn8ky6Vbavd1ZHeChRXtoxwRGCRd")));
        BOOST_CHECK(!DecodeSecret("5HsL2nZuEebU5nM3RxNVQD9GcAnvNMahqQskf4fkqHe54zwd14e").IsValid());
        BOOST_CHECK(!DecodeSecret("KwuVvu6hsuEMHrfFWJQV64tRrWX3QzqHH18JuAHYqYV6dqBvNKxd").IsValid());
        BOOST_CHECK(!IsValidDestination(DecodeDestination("1G9A9j6W8TLuh6dEeVwWeyibK1Uc5MfVFV")));
    }
    SelectParams(ChainType::MAIN);
}

BOOST_AUTO_TEST_CASE(denzuve_native_witness_rejection)
{
    // Independently generated valid witness addresses.
    // Denzuve deliberately supports Base58 destinations only.
    SelectParams(ChainType::MAIN);
    // P2WPKH (Bech32)
    BOOST_CHECK(!IsValidDestination(DecodeDestination("tao-disabled1qqypqxpq9qcrsszg2pvxq6rs0zqg3yyc5nfzw6z")));
    BOOST_CHECK(!IsValidDestination(DecodeDestination("TAO-DISABLED1QQYPQXPQ9QCRSSZG2PVXQ6RS0ZQG3YYC5NFZW6Z")));
    BOOST_CHECK(!DecodeSecret("tao-disabled1qqypqxpq9qcrsszg2pvxq6rs0zqg3yyc5nfzw6z").IsValid());
    // P2WSH (Bech32)
    BOOST_CHECK(!IsValidDestination(DecodeDestination("tao-disabled1qqypqxpq9qcrsszg2pvxq6rs0zqg3yyc5z5tpwxqergd3c8g7rusqz386fs")));
    BOOST_CHECK(!IsValidDestination(DecodeDestination("TAO-DISABLED1QQYPQXPQ9QCRSSZG2PVXQ6RS0ZQG3YYC5Z5TPWXQERGD3C8G7RUSQZ386FS")));
    BOOST_CHECK(!DecodeSecret("tao-disabled1qqypqxpq9qcrsszg2pvxq6rs0zqg3yyc5z5tpwxqergd3c8g7rusqz386fs").IsValid());
    // P2TR (Bech32m)
    BOOST_CHECK(!IsValidDestination(DecodeDestination("tao-disabled1pqypqxpq9qcrsszg2pvxq6rs0zqg3yyc5z5tpwxqergd3c8g7rusqgx8n3v")));
    BOOST_CHECK(!IsValidDestination(DecodeDestination("TAO-DISABLED1PQYPQXPQ9QCRSSZG2PVXQ6RS0ZQG3YYC5Z5TPWXQERGD3C8G7RUSQGX8N3V")));
    BOOST_CHECK(!DecodeSecret("tao-disabled1pqypqxpq9qcrsszg2pvxq6rs0zqg3yyc5z5tpwxqergd3c8g7rusqgx8n3v").IsValid());
    // UNKNOWN_WITNESS (Bech32m)
    BOOST_CHECK(!IsValidDestination(DecodeDestination("tao-disabled1zqypqxpq9qcrsszg2pvxq6rs0zqg3yyc5z5tpwxqergd3c8g7rusqqm7ul8")));
    BOOST_CHECK(!IsValidDestination(DecodeDestination("TAO-DISABLED1ZQYPQXPQ9QCRSSZG2PVXQ6RS0ZQG3YYC5Z5TPWXQERGD3C8G7RUSQQM7UL8")));
    BOOST_CHECK(!DecodeSecret("tao-disabled1zqypqxpq9qcrsszg2pvxq6rs0zqg3yyc5z5tpwxqergd3c8g7rusqqm7ul8").IsValid());
    SelectParams(ChainType::REGTEST);
    // P2WPKH (Bech32)
    BOOST_CHECK(!IsValidDestination(DecodeDestination("taoxrt1qqypqxpq9qcrsszg2pvxq6rs0zqg3yyc5uktta6")));
    BOOST_CHECK(!IsValidDestination(DecodeDestination("TAOXRT1QQYPQXPQ9QCRSSZG2PVXQ6RS0ZQG3YYC5UKTTA6")));
    BOOST_CHECK(!DecodeSecret("taoxrt1qqypqxpq9qcrsszg2pvxq6rs0zqg3yyc5uktta6").IsValid());
    // P2WSH (Bech32)
    BOOST_CHECK(!IsValidDestination(DecodeDestination("taoxrt1qqypqxpq9qcrsszg2pvxq6rs0zqg3yyc5z5tpwxqergd3c8g7rusqtha3fn")));
    BOOST_CHECK(!IsValidDestination(DecodeDestination("TAOXRT1QQYPQXPQ9QCRSSZG2PVXQ6RS0ZQG3YYC5Z5TPWXQERGD3C8G7RUSQTHA3FN")));
    BOOST_CHECK(!DecodeSecret("taoxrt1qqypqxpq9qcrsszg2pvxq6rs0zqg3yyc5z5tpwxqergd3c8g7rusqtha3fn").IsValid());
    // P2TR (Bech32m)
    BOOST_CHECK(!IsValidDestination(DecodeDestination("taoxrt1pqypqxpq9qcrsszg2pvxq6rs0zqg3yyc5z5tpwxqergd3c8g7rusqpqac30")));
    BOOST_CHECK(!IsValidDestination(DecodeDestination("TAOXRT1PQYPQXPQ9QCRSSZG2PVXQ6RS0ZQG3YYC5Z5TPWXQERGD3C8G7RUSQPQAC30")));
    BOOST_CHECK(!DecodeSecret("taoxrt1pqypqxpq9qcrsszg2pvxq6rs0zqg3yyc5z5tpwxqergd3c8g7rusqpqac30").IsValid());
    // UNKNOWN_WITNESS (Bech32m)
    BOOST_CHECK(!IsValidDestination(DecodeDestination("taoxrt1zqypqxpq9qcrsszg2pvxq6rs0zqg3yyc5z5tpwxqergd3c8g7rusqfayhly")));
    BOOST_CHECK(!IsValidDestination(DecodeDestination("TAOXRT1ZQYPQXPQ9QCRSSZG2PVXQ6RS0ZQG3YYC5Z5TPWXQERGD3C8G7RUSQFAYHLY")));
    BOOST_CHECK(!DecodeSecret("taoxrt1zqypqxpq9qcrsszg2pvxq6rs0zqg3yyc5z5tpwxqergd3c8g7rusqfayhly").IsValid());
    SelectParams(ChainType::MAIN);
}


BOOST_AUTO_TEST_CASE(aurzola_historical_p2sh_compatibility)
{
    SelectParams(ChainType::MAIN);

    const std::string primary{"31nM1WuowNDzocNxPPW9NQWJEtwWpjfcLj"};
    const std::string secondary{"EHFEaZFspRCXhkHP58q4wv8Ks29vhY28Rp"};

    const auto first = DecodeDestination(primary);
    const auto second = DecodeDestination(secondary);

    BOOST_REQUIRE(IsValidDestination(first));
    BOOST_REQUIRE(IsValidDestination(second));

    BOOST_CHECK(std::holds_alternative<ScriptHash>(first));
    BOOST_CHECK(std::holds_alternative<ScriptHash>(second));

    BOOST_CHECK(first == second);

    BOOST_CHECK_EQUAL(
        HexStr(GetScriptForDestination(first)),
        "a9140102030405060708090a0b0c0d0e0f101112131487");

    BOOST_CHECK_EQUAL(
        HexStr(GetScriptForDestination(second)),
        "a9140102030405060708090a0b0c0d0e0f101112131487");

    BOOST_CHECK_EQUAL(EncodeDestination(first), secondary);
    BOOST_CHECK_EQUAL(EncodeDestination(second), secondary);

    BOOST_CHECK(!IsValidDestinationString("M7zVKQKmtV5Rc7erVGVVC3khZbXxsS5HEX"));
    BOOST_CHECK(!IsValidDestinationString("41WWMk76AqXhwYZFyDedEoUVHmfn9DqdS"));
    BOOST_CHECK(!IsValidDestinationString("EHFEaZFspRCXhkHP58q4wv8Ks29vhY28R1"));

    BOOST_CHECK(!IsValidDestinationString("2MsLZ5FqqYpjM1Q1W4X81zMVZTF9gdbhVwd"));

    SelectParams(ChainType::REGTEST);

    const auto reg_first = DecodeDestination("2MsLZ5FqqYpjM1Q1W4X81zMVZTF9gdbhVwd");
    const auto reg_second = DecodeDestination(secondary);

    BOOST_REQUIRE(IsValidDestination(reg_first));
    BOOST_REQUIRE(IsValidDestination(reg_second));

    BOOST_CHECK(reg_first == reg_second);
    BOOST_CHECK_EQUAL(
        HexStr(GetScriptForDestination(reg_first)),
        "a9140102030405060708090a0b0c0d0e0f101112131487");

    BOOST_CHECK_EQUAL(
        EncodeDestination(reg_first), secondary);

    BOOST_CHECK(!IsValidDestinationString(primary));

    SelectParams(ChainType::MAIN);
}



BOOST_AUTO_TEST_CASE(aurzola_base58_bech32_prefix_collision)
{
    SelectParams(ChainType::MAIN);

    // Synthetic public vectors, independent of any production wallet.
    const auto first = DecodeDestination(
        "ERAHrdkKZiAYVjodgVaGZEs72mGT8YQEU7");
    const auto second = DecodeDestination(
        "ERa13QBfQJQTYqnGsUtZ2rWCLHtpXUqQAd");

    BOOST_REQUIRE(IsValidDestination(first));
    BOOST_REQUIRE(IsValidDestination(second));

    BOOST_CHECK(std::holds_alternative<ScriptHash>(first));
    BOOST_CHECK(std::holds_alternative<ScriptHash>(second));

    BOOST_CHECK_EQUAL(
        HexStr(GetScriptForDestination(first)),
        "a91457d3ac8534efa464eeb800b0fb366f5e6856043387");

    BOOST_CHECK_EQUAL(
        HexStr(GetScriptForDestination(second)),
        "a9145c4f9efd821f4352efc3f1b7f18b6cdbafa6ba3a87");

    BOOST_CHECK(first == DecodeDestination(
        "39hQHbQFgfC1bbuCzkFLyjF5Qe43CU76Ax"));

    BOOST_CHECK(second == DecodeDestination(
        "3A77UMqbXFRvehsrBjZdTLtAiAgQcJmkMo"));

    BOOST_CHECK(!IsValidDestinationString(
        "ERAHrdkKZiAYVjodgVaGZEs72mGT8YQEU1"));

    BOOST_CHECK(!IsValidDestinationString(
        "ERa13QBfQJQTYqnGsUtZ2rWCLHtpXUqQA1"));
}

BOOST_AUTO_TEST_CASE(aurzola_historical_segwit_v0)
{

    SelectParams(ChainType::MAIN);

    {
        const std::string key_address{
            "era1qqypqxpq9qcrsszg2pvxq6rs0zqg3yyc5smjajg"
        };

        const std::string script_address{
            "era1qqypqxpq9qcrsszg2pvxq6rs0zqg3yyc5z5tpwxqergd3c8g7rusq632dyy"
        };

        const auto key_dest = DecodeDestination(key_address);
        const auto script_dest = DecodeDestination(script_address);

        BOOST_REQUIRE(IsValidDestination(key_dest));
        BOOST_REQUIRE(IsValidDestination(script_dest));

        BOOST_CHECK(
            std::holds_alternative<WitnessV0KeyHash>(key_dest));

        BOOST_CHECK(
            std::holds_alternative<WitnessV0ScriptHash>(script_dest));

        BOOST_CHECK_EQUAL(
            HexStr(GetScriptForDestination(key_dest)),
            "00140102030405060708090a0b0c0d0e0f1011121314");

        BOOST_CHECK_EQUAL(
            HexStr(GetScriptForDestination(script_dest)),
            "00200102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f20");

        BOOST_CHECK_EQUAL(
            EncodeDestination(key_dest), key_address);

        BOOST_CHECK_EQUAL(
            EncodeDestination(script_dest), script_address);

        BOOST_CHECK(
            IsValidDestinationString(
                "ERA1QQYPQXPQ9QCRSSZG2PVXQ6RS0ZQG3YYC5SMJAJG"));

        BOOST_CHECK(!DecodeSecret(key_address).IsValid());
        BOOST_CHECK(!DecodeSecret(script_address).IsValid());
    }

    SelectParams(ChainType::REGTEST);

    {
        const std::string key_address{
            "rera1qqypqxpq9qcrsszg2pvxq6rs0zqg3yyc5z9sw3u"
        };

        const std::string script_address{
            "rera1qqypqxpq9qcrsszg2pvxq6rs0zqg3yyc5z5tpwxqergd3c8g7rusqt8jt7e"
        };

        const auto key_dest = DecodeDestination(key_address);
        const auto script_dest = DecodeDestination(script_address);

        BOOST_REQUIRE(IsValidDestination(key_dest));
        BOOST_REQUIRE(IsValidDestination(script_dest));

        BOOST_CHECK(
            std::holds_alternative<WitnessV0KeyHash>(key_dest));

        BOOST_CHECK(
            std::holds_alternative<WitnessV0ScriptHash>(script_dest));

        BOOST_CHECK_EQUAL(
            HexStr(GetScriptForDestination(key_dest)),
            "00140102030405060708090a0b0c0d0e0f1011121314");

        BOOST_CHECK_EQUAL(
            HexStr(GetScriptForDestination(script_dest)),
            "00200102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f20");

        BOOST_CHECK_EQUAL(
            EncodeDestination(key_dest), key_address);

        BOOST_CHECK_EQUAL(
            EncodeDestination(script_dest), script_address);

        BOOST_CHECK(
            IsValidDestinationString(
                "RERA1QQYPQXPQ9QCRSSZG2PVXQ6RS0ZQG3YYC5Z9SW3U"));

        BOOST_CHECK(!DecodeSecret(key_address).IsValid());
        BOOST_CHECK(!DecodeSecret(script_address).IsValid());
    }

    SelectParams(ChainType::MAIN);

    BOOST_CHECK(
        !IsValidDestinationString("rera1qqypqxpq9qcrsszg2pvxq6rs0zqg3yyc5z9sw3u"));

    BOOST_CHECK(
        !IsValidDestinationString("rera1qqypqxpq9qcrsszg2pvxq6rs0zqg3yyc5z5tpwxqergd3c8g7rusqt8jt7e"));

    BOOST_CHECK(
        !IsValidDestinationString("bc1qqypqxpq9qcrsszg2pvxq6rs0zqg3yyc5fcj4z3"));

    BOOST_CHECK(
        !IsValidDestinationString("era1qqypqxpq9qcrsszg2pvxq6rs0zqg3yycq2scrf"));

    BOOST_CHECK(
        !IsValidDestinationString("era1qqypqxpq9qcrsszg2pvxq6rs0zqg3yyc598z3h2"));

    BOOST_CHECK(
        !IsValidDestinationString("era1qqypqxpq9qcrsszg2pvxq6rs0zqg3yyc5smjajq"));

    BOOST_CHECK(
        !IsValidDestinationString("Era1qqypqxpq9qcrsszg2pvxq6rs0zqg3yyc5smjajg"));

    BOOST_CHECK(
        !IsValidDestinationString("era1pqypqxpq9qcrsszg2pvxq6rs0zqg3yyc5z5tpwxqergd3c8g7rusq966ge6"));

    BOOST_CHECK(
        !IsValidDestinationString("era1pqypqxpq9qcrsszg2pvxq6rs0zqg3yyc5z5tpwxqergd3c8g7rusqsx2yuc"));

    SelectParams(ChainType::REGTEST);

    BOOST_CHECK(
        !IsValidDestinationString("era1qqypqxpq9qcrsszg2pvxq6rs0zqg3yyc5smjajg"));

    SelectParams(ChainType::MAIN);
}

BOOST_AUTO_TEST_SUITE_END()
