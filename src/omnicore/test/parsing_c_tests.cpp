#include <omnicore/test/utils_tx.h>

#include <omnicore/createpayload.h>
#include <omnicore/encoding.h>
#include <omnicore/omnicore.h>
#include <omnicore/parsing.h>
#include <omnicore/rules.h>
#include <omnicore/script.h>
#include <omnicore/tx.h>

#include <base58.h>
#include <coins.h>
#include <key_io.h>
#include <primitives/transaction.h>
#include <script/script.h>
#include <script/standard.h>
#include <test/util/setup_common.h>
#include <util/strencodings.h>

#include <stdint.h>
#include <limits>
#include <vector>

#include <boost/test/unit_test.hpp>

using namespace mastercore;

BOOST_FIXTURE_TEST_SUITE(omnicore_parsing_c_tests, TestingSetup)

/** Creates a dummy transaction with the given inputs and outputs. */
static CTransaction TxClassC(CCoinsViewCache& view, const std::vector<CTxOut>& txInputs, const std::vector<CTxOut>& txOuts)
{
    CMutableTransaction mutableTx;

    // Inputs:
    for (const auto& txOut : txInputs)
    {
        // Create transaction for input:
        CMutableTransaction inputTx;
        inputTx.vout.push_back(txOut);
        CTransaction tx(inputTx);

        Coin newcoin;
        newcoin.out.scriptPubKey = txOut.scriptPubKey;
        newcoin.out.nValue = txOut.nValue;
        view.AddCoin(COutPoint(tx.GetHash(), 0), std::move(newcoin), true);

        // Add input:
        CTxIn txIn(tx.GetHash(), 0);
        mutableTx.vin.push_back(txIn);
    }

    for (std::vector<CTxOut>::const_iterator it = txOuts.begin(); it != txOuts.end(); ++it)
    {
        const CTxOut& txOut = *it;
        mutableTx.vout.push_back(txOut);
    }

    return CTransaction(mutableTx);
}

/** Helper to create a CTxOut object. */
static CTxOut createTxOut(int64_t amount, const std::string& dest)
{
    return CTxOut(amount, GetScriptForDestination(DecodeDestination(dest)));
}

BOOST_AUTO_TEST_CASE(reference_identification)
{
    CCoinsViewCacheOnly view;
    {
        int nBlock = ConsensusParams().NULLDATA_BLOCK;

        std::vector<CTxOut> txInputs;
        txInputs.push_back(createTxOut(5000000, "1NNQKWM8mC35pBNPxV1noWFZEw7A5X6zXz"));

        std::vector<CTxOut> txOutputs;
        txOutputs.push_back(OpReturn_SimpleSend());
        txOutputs.push_back(createTxOut(2700000, EncodeDestination(ExodusAddress())));

        CTransaction dummyTx = TxClassC(view, txInputs, txOutputs);

        CMPTransaction metaTx;
        BOOST_CHECK(ParseTransaction(view, dummyTx, nBlock, 1, metaTx) == 0);
        BOOST_CHECK(metaTx.getReceiver().empty());
        BOOST_CHECK_EQUAL(metaTx.getFeePaid(), 2300000);
        BOOST_CHECK_EQUAL(metaTx.getSender(), "1NNQKWM8mC35pBNPxV1noWFZEw7A5X6zXz");
        BOOST_CHECK_EQUAL(metaTx.getPayload(), "00000000000000070000000006dac2c0");
    }
    {
        int nBlock = ConsensusParams().NULLDATA_BLOCK + 1000;

        std::vector<CTxOut> txInputs;
        txInputs.push_back(createTxOut(6000, "3NfRfUekDSzgSyohRro9jXD1AqDALN321P"));

        std::vector<CTxOut> txOutputs;
        txOutputs.push_back(OpReturn_SimpleSend());
        txOutputs.push_back(createTxOut(6000, "3QHw8qKf1vQkMnSVXarq7N4PYzz1G3mAK4"));

        CTransaction dummyTx = TxClassC(view, txInputs, txOutputs);

        CMPTransaction metaTx;
        BOOST_CHECK(ParseTransaction(view, dummyTx, nBlock, 1, metaTx) == 0);
        BOOST_CHECK_EQUAL(metaTx.getFeePaid(), 0);
        BOOST_CHECK_EQUAL(metaTx.getSender(), "3NfRfUekDSzgSyohRro9jXD1AqDALN321P");
        BOOST_CHECK_EQUAL(metaTx.getReceiver(), "3QHw8qKf1vQkMnSVXarq7N4PYzz1G3mAK4");
        BOOST_CHECK_EQUAL(metaTx.getPayload(), "00000000000000070000000006dac2c0");
    }
    {
        int nBlock = std::numeric_limits<int>::max();

        std::vector<CTxOut> txInputs;
        txInputs.push_back(createTxOut(80000, "1M773vkrQDtBpkorfHTdctRo6kHxb4fXuT"));

        std::vector<CTxOut> txOutputs;
        txOutputs.push_back(OpReturn_SimpleSend());
        txOutputs.push_back(createTxOut(6000, "1M773vkrQDtBpkorfHTdctRo6kHxb4fXuT"));

        CTransaction dummyTx = TxClassC(view, txInputs, txOutputs);

        CMPTransaction metaTx;
        BOOST_CHECK(ParseTransaction(view, dummyTx, nBlock, 1, metaTx) == 0);
        BOOST_CHECK_EQUAL(metaTx.getFeePaid(), 74000);
        BOOST_CHECK_EQUAL(metaTx.getSender(), "1M773vkrQDtBpkorfHTdctRo6kHxb4fXuT");
        BOOST_CHECK_EQUAL(metaTx.getReceiver(), "1M773vkrQDtBpkorfHTdctRo6kHxb4fXuT");
        BOOST_CHECK_EQUAL(metaTx.getPayload(), "00000000000000070000000006dac2c0");
    }
    {
        int nBlock = std::numeric_limits<int>::max();

        std::vector<CTxOut> txInputs;
        txInputs.push_back(createTxOut(80000, "19NNUnwsKZK5dCnDCZ7pqeruL2syA8hSVh"));

        std::vector<CTxOut> txOutputs;
        txOutputs.push_back(OpReturn_SimpleSend());
        txOutputs.push_back(createTxOut(6000, "3NjfEthPHg6GEH9j7o4j4BGGZafBX2yw8j"));
        txOutputs.push_back(PayToPubKey_Unrelated());
        txOutputs.push_back(NonStandardOutput());
        txOutputs.push_back(createTxOut(6000, "37pwWHk1oFaWxVsnYKfGs7Lyt5yJEVomTH"));
        txOutputs.push_back(PayToBareMultisig_1of3());
        txOutputs.push_back(createTxOut(6000, "19NNUnwsKZK5dCnDCZ7pqeruL2syA8hSVh"));

        CTransaction dummyTx = TxClassC(view, txInputs, txOutputs);

        CMPTransaction metaTx;
        BOOST_CHECK(ParseTransaction(view, dummyTx, nBlock, 1, metaTx) == 0);
        BOOST_CHECK_EQUAL(metaTx.getSender(), "19NNUnwsKZK5dCnDCZ7pqeruL2syA8hSVh");
        BOOST_CHECK_EQUAL(metaTx.getReceiver(), "37pwWHk1oFaWxVsnYKfGs7Lyt5yJEVomTH");
    }
    {
        int nBlock = std::numeric_limits<int>::max();

        std::vector<CTxOut> txInputs;
        txInputs.push_back(createTxOut(55550, "35iqJySouevicrYzMhjKSsqokSGwGovGov"));

        std::vector<CTxOut> txOutputs;
        txOutputs.push_back(createTxOut(6000, "3NjfEthPHg6GEH9j7o4j4BGGZafBX2yw8j"));
        txOutputs.push_back(PayToPubKey_Unrelated());
        txOutputs.push_back(NonStandardOutput());
        txOutputs.push_back(createTxOut(6000, "35iqJySouevicrYzMhjKSsqokSGwGovGov"));
        txOutputs.push_back(createTxOut(6000, "35iqJySouevicrYzMhjKSsqokSGwGovGov"));
        txOutputs.push_back(PayToPubKeyHash_Exodus());
        txOutputs.push_back(OpReturn_SimpleSend());

        CTransaction dummyTx = TxClassC(view, txInputs, txOutputs);

        CMPTransaction metaTx;
        BOOST_CHECK(ParseTransaction(view, dummyTx, nBlock, 1, metaTx) == 0);
        BOOST_CHECK_EQUAL(metaTx.getSender(), "35iqJySouevicrYzMhjKSsqokSGwGovGov");
        BOOST_CHECK_EQUAL(metaTx.getReceiver(), "35iqJySouevicrYzMhjKSsqokSGwGovGov");
    }
}

BOOST_AUTO_TEST_CASE(empty_op_return)
{
    CCoinsViewCacheOnly view;
    {
        int nBlock = std::numeric_limits<int>::max();

        std::vector<CTxOut> txInputs;
        txInputs.push_back(createTxOut(900000, "35iqJySouevicrYzMhjKSsqokSGwGovGov"));

        std::vector<CTxOut> txOutputs;
        txOutputs.push_back(OpReturn_PlainMarker());
        txOutputs.push_back(PayToPubKeyHash_Unrelated());

        CTransaction dummyTx = TxClassC(view, txInputs, txOutputs);

        CMPTransaction metaTx;
        BOOST_CHECK(ParseTransaction(view, dummyTx, nBlock, 1, metaTx) == 0);
        BOOST_CHECK(metaTx.getPayload().empty());
        BOOST_CHECK_EQUAL(metaTx.getSender(), "35iqJySouevicrYzMhjKSsqokSGwGovGov");
        // via PayToPubKeyHash_Unrelated:
        BOOST_CHECK_EQUAL(metaTx.getReceiver(), "1f2dj45pxYb8BCW5sSbCgJ5YvXBfSapeX");
    }
}


BOOST_AUTO_TEST_CASE(trimmed_op_return)
{
    {
        int nBlock = std::numeric_limits<int>::max();

        std::vector<CTxOut> txInputs;
        txInputs.push_back(createTxOut(100000, "3LzuqJs1deHYeFyJz5JXqrZXpuMk3GBEX2"));

        std::vector<CTxOut> txOutputs;

        std::vector<unsigned char> vchFiller(MAX_PACKETS * PACKET_SIZE, 0x07);
        std::vector<unsigned char> vchPayload = GetOmMarker();
        vchPayload.insert(vchPayload.end(), vchFiller.begin(), vchFiller.end());

        // These will be trimmed:
        vchPayload.push_back(0x44);
        vchPayload.push_back(0x44);
        vchPayload.push_back(0x44);

        CScript scriptPubKey;
        scriptPubKey << OP_RETURN;
        scriptPubKey << vchPayload;
        CTxOut txOut = CTxOut(0, scriptPubKey);
        txOutputs.push_back(txOut);

        CCoinsViewCacheOnly view;
        CTransaction dummyTx = TxClassC(view, txInputs, txOutputs);

        CMPTransaction metaTx;
        BOOST_CHECK(ParseTransaction(view, dummyTx, nBlock, 1, metaTx) == 0);
        BOOST_CHECK_EQUAL(metaTx.getSender(), "3LzuqJs1deHYeFyJz5JXqrZXpuMk3GBEX2");
        BOOST_CHECK_EQUAL(metaTx.getPayload(), HexStr(vchFiller.begin(), vchFiller.end()));
        BOOST_CHECK_EQUAL(metaTx.getPayload().size() / 2, MAX_PACKETS * PACKET_SIZE);
    }
}

BOOST_AUTO_TEST_CASE(multiple_op_return_short)
{
    {
        int nBlock = ConsensusParams().NULLDATA_BLOCK;

        std::vector<CTxOut> txInputs;
        txInputs.push_back(createTxOut(100000, "13ZXjcDDUY3cRTPFXVfwmFR9Mz2WpnF5PP"));

        std::vector<CTxOut> txOutputs;
        {
            CScript scriptPubKey;
            scriptPubKey << OP_RETURN << ParseHex("6f6d6e690000111122223333");
            CTxOut txOut = CTxOut(0, scriptPubKey);
            txOutputs.push_back(txOut);
        }
        {
            CScript scriptPubKey;
            scriptPubKey << OP_RETURN;
            CTxOut txOut = CTxOut(0, scriptPubKey);
            txOutputs.push_back(txOut);
        }
        {
            CScript scriptPubKey;
            scriptPubKey << OP_RETURN << ParseHex("6f6d6e690001000200030004");
            CTxOut txOut = CTxOut(0, scriptPubKey);
            txOutputs.push_back(txOut);
        }
        {
            CScript scriptPubKey;
            scriptPubKey << OP_RETURN << ParseHex("6f6d6e69");
            CTxOut txOut = CTxOut(0, scriptPubKey);
            txOutputs.push_back(txOut);
        }
        CCoinsViewCacheOnly view;
        CTransaction dummyTx = TxClassC(view, txInputs, txOutputs);

        CMPTransaction metaTx;
        BOOST_CHECK(ParseTransaction(view, dummyTx, nBlock, 1, metaTx) == 0);
        BOOST_CHECK_EQUAL(metaTx.getSender(), "13ZXjcDDUY3cRTPFXVfwmFR9Mz2WpnF5PP");
        BOOST_CHECK_EQUAL(metaTx.getPayload(), "00001111222233330001000200030004");
    }
}

BOOST_AUTO_TEST_CASE(multiple_op_return)
{
    {
        int nBlock = ConsensusParams().NULLDATA_BLOCK;

        std::vector<CTxOut> txInputs;
        txInputs.push_back(createTxOut(100000, "3LzuqJs1deHYeFyJz5JXqrZXpuMk3GBEX2"));

        std::vector<CTxOut> txOutputs;
        {
            CScript scriptPubKey;
            scriptPubKey << OP_RETURN << ParseHex("6f6d6e691222222222222222222222222223");
            CTxOut txOut = CTxOut(0, scriptPubKey);
            txOutputs.push_back(txOut);
        }
        {
            CScript scriptPubKey;
            scriptPubKey << OP_RETURN << ParseHex("6f6d6e694555555555555555555555555556");
            CTxOut txOut = CTxOut(5, scriptPubKey);
            txOutputs.push_back(txOut);
        }
        {
            CScript scriptPubKey;
            scriptPubKey << OP_RETURN << ParseHex("6f6d6e69788888888889");
            CTxOut txOut = CTxOut(0, scriptPubKey);
            txOutputs.push_back(txOut);
        }
        {
            CScript scriptPubKey; // has no marker and will be ignored!
            scriptPubKey << OP_RETURN << ParseHex("4d756c686f6c6c616e64204472697665");
            CTxOut txOut = CTxOut(0, scriptPubKey);
            txOutputs.push_back(txOut);
        }
        {
            CScript scriptPubKey;
            scriptPubKey << OP_RETURN << ParseHex("6f6d6e69ffff11111111111111111111"
                    "11111111111111111111111111111111111111111111111111111111111111"
                    "11111111111111111111111111111111111111111111111111111111111111"
                    "111111111111111111111111111111111111111111111117");
            CTxOut txOut = CTxOut(0, scriptPubKey);
            txOutputs.push_back(txOut);
        }

        CCoinsViewCacheOnly view;
        CTransaction dummyTx = TxClassC(view, txInputs, txOutputs);

        CMPTransaction metaTx;
        BOOST_CHECK(ParseTransaction(view, dummyTx, nBlock, 1, metaTx) == 0);
        BOOST_CHECK_EQUAL(metaTx.getSender(), "3LzuqJs1deHYeFyJz5JXqrZXpuMk3GBEX2");
        BOOST_CHECK_EQUAL(metaTx.getPayload(), "12222222222222222222222222234555555"
                "555555555555555555556788888888889ffff11111111111111111111111111111"
                "111111111111111111111111111111111111111111111111111111111111111111"
                "111111111111111111111111111111111111111111111111111111111111111111"
                "1111111111111111111111111111117");
    }
}

BOOST_AUTO_TEST_CASE(multiple_op_return_pushes)
{
    CCoinsViewCacheOnly view;
    {
        int nBlock = std::numeric_limits<int>::max();

        std::vector<CTxOut> txInputs;
        txInputs.push_back(createTxOut(100000, "3LzuqJs1deHYeFyJz5JXqrZXpuMk3GBEX2"));
        txInputs.push_back(PayToBareMultisig_3of5());

        std::vector<CTxOut> txOutputs;
        txOutputs.push_back(OpReturn_SimpleSend());
        txOutputs.push_back(PayToScriptHash_Unrelated());
        txOutputs.push_back(OpReturn_MultiSimpleSend());

        CTransaction dummyTx = TxClassC(view, txInputs, txOutputs);

        CMPTransaction metaTx;
        BOOST_CHECK(ParseTransaction(view, dummyTx, nBlock, 1, metaTx) == 0);
        BOOST_CHECK_EQUAL(metaTx.getSender(), "3LzuqJs1deHYeFyJz5JXqrZXpuMk3GBEX2");
        BOOST_CHECK_EQUAL(metaTx.getPayload(),
                // OpReturn_SimpleSend (without marker):
                "00000000000000070000000006dac2c0"
                // OpReturn_MultiSimpleSend (without marker):
                "00000000000000070000000000002329"
                "0062e907b15cbf27d5425399ebf6f0fb50ebb88f18"
                "000000000000001f0000000001406f40"
                "05da59767e81f4b019fe9f5984dbaa4f61bf197967");
    }
    {
        int nBlock = ConsensusParams().NULLDATA_BLOCK;

        std::vector<CTxOut> txInputs;
        txInputs.push_back(createTxOut(100000, "3LzuqJs1deHYeFyJz5JXqrZXpuMk3GBEX2"));

        std::vector<CTxOut> txOutputs;
        {
            CScript scriptPubKey;
            scriptPubKey << OP_RETURN;
            scriptPubKey << ParseHex("6f6d6e6900000000000000010000000006dac2c0");
            scriptPubKey << ParseHex("00000000000000030000000000000d48");
            CTxOut txOut = CTxOut(0, scriptPubKey);
            txOutputs.push_back(txOut);
        }

        CTransaction dummyTx = TxClassC(view, txInputs, txOutputs);

        CMPTransaction metaTx;
        BOOST_CHECK(ParseTransaction(view, dummyTx, nBlock, 1, metaTx) == 0);
        BOOST_CHECK_EQUAL(metaTx.getSender(), "3LzuqJs1deHYeFyJz5JXqrZXpuMk3GBEX2");
        BOOST_CHECK_EQUAL(metaTx.getPayload(),
                "00000000000000010000000006dac2c000000000000000030000000000000d48");
    }
    {
        int nBlock = std::numeric_limits<int>::max();

        std::vector<CTxOut> txInputs;
        txInputs.push_back(createTxOut(100000, "3LzuqJs1deHYeFyJz5JXqrZXpuMk3GBEX2"));

        std::vector<CTxOut> txOutputs;
        {
          CScript scriptPubKey;
          scriptPubKey << OP_RETURN;
          scriptPubKey << ParseHex("6f6d6e69");
          scriptPubKey << ParseHex("00000000000000010000000006dac2c0");
          CTxOut txOut = CTxOut(0, scriptPubKey);
          txOutputs.push_back(txOut);
        }

        CTransaction dummyTx = TxClassC(view, txInputs, txOutputs);

        CMPTransaction metaTx;
        BOOST_CHECK(ParseTransaction(view, dummyTx, nBlock, 1, metaTx) == 0);
        BOOST_CHECK_EQUAL(metaTx.getPayload(), "00000000000000010000000006dac2c0");
    }
    {
        /**
         * The following transaction is invalid, because the first pushed data
         * doesn't contain the class C marker.
         */
        int nBlock = ConsensusParams().NULLDATA_BLOCK;

        std::vector<CTxOut> txInputs;
        txInputs.push_back(createTxOut(100000, "3LzuqJs1deHYeFyJz5JXqrZXpuMk3GBEX2"));

        std::vector<CTxOut> txOutputs;
        {
            CScript scriptPubKey;
            scriptPubKey << OP_RETURN;
            scriptPubKey << ParseHex("6f6d");
            scriptPubKey << ParseHex("6e69");
            scriptPubKey << ParseHex("00000000000000010000000006dac2c0");
            CTxOut txOut = CTxOut(0, scriptPubKey);
            txOutputs.push_back(txOut);
        }

        CTransaction dummyTx = TxClassC(view, txInputs, txOutputs);

        CMPTransaction metaTx;
        BOOST_CHECK(ParseTransaction(view, dummyTx, nBlock, 1, metaTx) != 0);
    }
}

BOOST_AUTO_TEST_CASE(sendtomany_total_overflow_no_wrap)
{
    CCoinsViewCacheOnly view;
    int nBlock = ConsensusParams().NULLDATA_BLOCK;

    std::vector<CTxOut> txInputs;
    txInputs.push_back(createTxOut(100000, "3LzuqJs1deHYeFyJz5JXqrZXpuMk3GBEX2"));

    // Two receiver entries whose uint64_t values would wrap around 2^64 to 1 if added unchecked.
    std::vector<std::tuple<uint8_t, uint64_t>> overflowOutputs{
        std::make_tuple(uint8_t{1}, std::numeric_limits<uint64_t>::max() - 99ULL),
        std::make_tuple(uint8_t{2}, uint64_t{101ULL}),
    };
    std::vector<unsigned char> payload = CreatePayload_SendToMany(OMNI_PROPERTY_TMSC, overflowOutputs);

    std::vector<CTxOut> txOutputs;
    {
        std::vector<unsigned char> data = ParseHex("6f6d6e69");
        data.insert(data.end(), payload.begin(), payload.end());
        CScript scriptPubKey;
        scriptPubKey << OP_RETURN << data;
        txOutputs.push_back(CTxOut(0, scriptPubKey));
    }
    txOutputs.push_back(createTxOut(546, "1NNQKWM8mC35pBNPxV1noWFZEw7A5X6zXz"));
    txOutputs.push_back(createTxOut(546, "3QHw8qKf1vQkMnSVXarq7N4PYzz1G3mAK4"));

    CTransaction dummyTx = TxClassC(view, txInputs, txOutputs);

    CMPTransaction metaTx;
    BOOST_CHECK_EQUAL(ParseTransaction(view, dummyTx, nBlock, 1, metaTx), 0);
    BOOST_CHECK(metaTx.interpret_Transaction());
    BOOST_CHECK(metaTx.getAmount() > static_cast<uint64_t>(MAX_INT_8_BYTES));
}

BOOST_AUTO_TEST_CASE(bounded_string_decoding_and_pkt_clamp)
{
    const std::string addr{"1NNQKWM8mC35pBNPxV1noWFZEw7A5X6zXz"};
    const unsigned int maxPayloadLen = 1 + MAX_PACKETS * PACKET_SIZE;

    // Oversized Set() must clamp to sizeof(pkt) - 1 and preserve NUL sentinel.
    std::vector<unsigned char> fullBuf(maxPayloadLen, 'A');
    fullBuf[0] = 0x00; fullBuf[1] = 0x00;
    fullBuf[2] = 0x00; fullBuf[3] = 50; // Tx 50 (CreatePropertyFixed)
    CMPTransaction clampedTx;
    clampedTx.Set(addr, addr, 0, uint256(), 500000, 0, fullBuf.data(), fullBuf.size(), 0, 0);
    BOOST_CHECK_EQUAL(clampedTx.getPayloadSize(), static_cast<int>(maxPayloadLen - 1));
    BOOST_CHECK(!clampedTx.interpret_Transaction());

    // Non-NUL max-length payloads for Tx 50, 51, 54 must be cleanly rejected.
    for (uint16_t txType : {uint16_t{50}, uint16_t{51}, uint16_t{54}}) {
        std::vector<unsigned char> p(maxPayloadLen - 1, 'X');
        p[0] = 0x00; p[1] = 0x00;
        p[2] = static_cast<unsigned char>(txType >> 8);
        p[3] = static_cast<unsigned char>(txType & 0xFF);
        CMPTransaction tx;
        tx.Set(addr, addr, 0, uint256(), 500000, 0, p.data(), p.size(), 0, 0);
        BOOST_CHECK(!tx.interpret_Transaction());
    }

    // Optional-string payloads (Tx 55, 201, 65535) without NUL must stay bounded and valid.
    const std::string expectedMax(SP_STRING_FIELD_LEN - 1, 'Y');
    for (uint16_t txType : {uint16_t{55}, uint16_t{201}, uint16_t{65535}}) {
        std::vector<unsigned char> p(maxPayloadLen - 1, 'Y');
        p[0] = 0x00; p[1] = 0x00;
        p[2] = static_cast<unsigned char>(txType >> 8);
        p[3] = static_cast<unsigned char>(txType & 0xFF);
        CMPTransaction tx;
        tx.Set(addr, addr, 0, uint256(), 500000, 0, p.data(), p.size(), 0, 0);
        BOOST_CHECK(tx.interpret_Transaction());
        if (txType == 65535) {
            BOOST_CHECK_EQUAL(tx.getAlertMessage(), expectedMax);
        } else {
            BOOST_CHECK_EQUAL(tx.getNonFungibleData(), expectedMax);
        }
    }

    // Short unterminated and NUL-terminated optional strings must decode their exact values.
    {
        // Tx 55 (GrantTokens): 16-byte header + optional data
        std::vector<unsigned char> p(16 + 10, 'G');
        p[0] = 0x00; p[1] = 0x00; p[2] = 0x00; p[3] = 55;
        CMPTransaction txShort;
        txShort.Set(addr, addr, 0, uint256(), 500000, 0, p.data(), p.size(), 0, 0);
        BOOST_CHECK(txShort.interpret_Transaction());
        BOOST_CHECK_EQUAL(txShort.getNonFungibleData(), std::string(10, 'G'));

        std::vector<unsigned char> pNul(16 + 7, 0);
        pNul[0] = 0x00; pNul[1] = 0x00; pNul[2] = 0x00; pNul[3] = 55;
        memcpy(pNul.data() + 16, "abc\0XYZ", 7);
        CMPTransaction txNul;
        txNul.Set(addr, addr, 0, uint256(), 500000, 0, pNul.data(), pNul.size(), 0, 0);
        BOOST_CHECK(txNul.interpret_Transaction());
        BOOST_CHECK_EQUAL(txNul.getNonFungibleData(), "abc");
    }
    {
        // Tx 201 (NonFungibleData): 25-byte header + optional data
        std::vector<unsigned char> p(25 + 10, 'N');
        p[0] = 0x00; p[1] = 0x00; p[2] = 0x00; p[3] = 201;
        CMPTransaction txShort;
        txShort.Set(addr, addr, 0, uint256(), 500000, 0, p.data(), p.size(), 0, 0);
        BOOST_CHECK(txShort.interpret_Transaction());
        BOOST_CHECK_EQUAL(txShort.getNonFungibleData(), std::string(10, 'N'));

        std::vector<unsigned char> pNul(25 + 8, 0);
        pNul[0] = 0x00; pNul[1] = 0x00; pNul[2] = 0x00; pNul[3] = 201;
        memcpy(pNul.data() + 25, "nft\0TAIL", 8);
        CMPTransaction txNul;
        txNul.Set(addr, addr, 0, uint256(), 500000, 0, pNul.data(), pNul.size(), 0, 0);
        BOOST_CHECK(txNul.interpret_Transaction());
        BOOST_CHECK_EQUAL(txNul.getNonFungibleData(), "nft");
    }
    {
        // Tx 65535 (Alert): 10-byte header + optional alert text
        std::vector<unsigned char> p(10 + 10, 'A');
        p[0] = 0x00; p[1] = 0x00; p[2] = 0xFF; p[3] = 0xFF;
        CMPTransaction txShort;
        txShort.Set(addr, addr, 0, uint256(), 500000, 0, p.data(), p.size(), 0, 0);
        BOOST_CHECK(txShort.interpret_Transaction());
        BOOST_CHECK_EQUAL(txShort.getAlertMessage(), std::string(10, 'A'));

        std::vector<unsigned char> pNul(10 + 8, 0);
        pNul[0] = 0x00; pNul[1] = 0x00; pNul[2] = 0xFF; pNul[3] = 0xFF;
        memcpy(pNul.data() + 10, "alrt\0END", 8);
        CMPTransaction txNul;
        txNul.Set(addr, addr, 0, uint256(), 500000, 0, pNul.data(), pNul.size(), 0, 0);
        BOOST_CHECK(txNul.interpret_Transaction());
        BOOST_CHECK_EQUAL(txNul.getAlertMessage(), "alrt");
    }
}

BOOST_AUTO_TEST_SUITE_END()
