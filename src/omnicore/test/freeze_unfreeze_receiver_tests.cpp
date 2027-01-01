#include <omnicore/createpayload.h>
#include <omnicore/omnicore.h>
#include <omnicore/parsing.h>
#include <omnicore/rules.h>
#include <omnicore/tx.h>

#include <chainparams.h>
#include <chainparamsbase.h>
#include <key.h>
#include <key_io.h>
#include <pubkey.h>
#include <script/standard.h>
#include <test/util/setup_common.h>
#include <uint256.h>

#include <boost/test/unit_test.hpp>

#include <limits>
#include <string>
#include <vector>

using namespace mastercore;

struct RegtestSetup : BasicTestingSetup {
    RegtestSetup() : BasicTestingSetup(CBaseChainParams::REGTEST) {}
};

BOOST_FIXTURE_TEST_SUITE(omnicore_freeze_unfreeze_receiver_tests, RegtestSetup)

namespace {
const std::string kPreset = "preset-reference-must-not-survive";

std::vector<unsigned char> LegacyPayload(uint16_t type, unsigned char version)
{
    std::vector<unsigned char> payload(37, 0);
    payload[0] = 0;
    payload[1] = 0;
    payload[2] = static_cast<unsigned char>(type >> 8);
    payload[3] = static_cast<unsigned char>(type & 0xff);
    payload[7] = 1; // property id 1
    payload[15] = 1; // amount 1
    payload[16] = version;
    for (int i = 0; i < 20; ++i) {
        payload[17 + i] = static_cast<unsigned char>(i + 1);
    }
    return payload;
}

std::vector<unsigned char> WitnessPayload(uint16_t type)
{
    std::vector<unsigned char> payload(50, 0);
    payload[2] = static_cast<unsigned char>(type >> 8);
    payload[3] = static_cast<unsigned char>(type & 0xff);
    payload[7] = 1;
    payload[15] = 1;
    payload[16] = WITNESS_V0_BYTE;
    for (int i = 0; i < 32; ++i) {
        payload[17 + i] = static_cast<unsigned char>(0xa0 + i);
    }
    payload[49] = WITNESS_V0_PROGRAM_MARKER;
    return payload;
}

bool Interpret(const std::vector<unsigned char>& payload, int block, CMPTransaction& tx)
{
    uint256 txid;
    txid.SetNull();
    tx.SetNull();
    tx.Set("sender", kPreset, 0, txid, block, 0,
        const_cast<unsigned char*>(payload.data()),
        static_cast<unsigned int>(payload.size()), OMNI_CLASS_B, 0);
    return tx.interpret_Transaction();
}

std::string ExpectedLegacy(unsigned char version, const std::vector<unsigned char>& payload)
{
    uint160 hash;
    memcpy(&hash, &payload[17], 20);
    return HashToAddress(version, hash);
}

std::string ExpectedWitness(const std::vector<unsigned char>& payload)
{
    uint256 hash;
    memcpy(&hash, &payload[17], 32);
    return EncodeDestination(WitnessV0ScriptHash(hash));
}

std::vector<unsigned char> TaprootPayload(uint16_t type, const XOnlyPubKey& key)
{
    std::vector<unsigned char> payload(49, 0);
    payload[2] = static_cast<unsigned char>(type >> 8);
    payload[3] = static_cast<unsigned char>(type & 0xff);
    payload[7] = 1;
    payload[15] = 1;
    payload[16] = WITNESS_V1_BYTE;
    memcpy(&payload[17], key.data(), 32);
    return payload;
}

std::string ExpectedTaproot(const std::vector<unsigned char>& payload)
{
    uint256 hash;
    memcpy(&hash, &payload[17], 32);
    return EncodeDestination(WitnessV1Taproot(XOnlyPubKey{hash}));
}

XOnlyPubKey FreshTaprootKey()
{
    CKey key;
    key.MakeNewKey(true);
    return XOnlyPubKey(key.GetPubKey());
}
} // namespace

BOOST_AUTO_TEST_CASE(witness_active_legacy_and_padded_class_b)
{
    BOOST_REQUIRE_EQUAL(Params().NetworkIDString(), "regtest");
    BOOST_REQUIRE(ConsensusParams().WITNESS_V0_BLOCK == 0);

    for (uint16_t type : {uint16_t{185}, uint16_t{186}}) {
        auto payload = LegacyPayload(type, 111);
        const std::string expected = ExpectedLegacy(111, payload);
        BOOST_REQUIRE(!expected.empty());

        CMPTransaction exact;
        BOOST_CHECK(Interpret(payload, 200, exact));
        BOOST_CHECK_EQUAL(exact.getReceiver(), expected);
        BOOST_CHECK(exact.getReceiver() != kPreset);

        auto padded = payload;
        padded.resize(60, 0);
        CMPTransaction class_b;
        BOOST_CHECK(Interpret(padded, 200, class_b));
        BOOST_CHECK_EQUAL(class_b.getReceiver(), expected);

        auto junk = padded;
        junk[59] = 0x01;
        CMPTransaction rejected;
        BOOST_CHECK(!Interpret(junk, 200, rejected));
        BOOST_CHECK(rejected.getReceiver() != kPreset);
    }
}

BOOST_AUTO_TEST_CASE(witness_active_p2wpkh_legacy_form)
{
    for (uint16_t type : {uint16_t{185}, uint16_t{186}}) {
        auto payload = LegacyPayload(type, WITNESS_V0_BYTE);
        const std::string expected = ExpectedLegacy(WITNESS_V0_BYTE, payload);
        BOOST_REQUIRE(!expected.empty());

        CMPTransaction exact;
        BOOST_CHECK(Interpret(payload, 200, exact));
        BOOST_CHECK_EQUAL(exact.getReceiver(), expected);

        auto padded = payload;
        padded.resize(60, 0);
        CMPTransaction class_b;
        BOOST_CHECK(Interpret(padded, 200, class_b));
        BOOST_CHECK_EQUAL(class_b.getReceiver(), expected);
    }
}

BOOST_AUTO_TEST_CASE(witness_active_witness_form_and_padded_class_b)
{
    for (uint16_t type : {uint16_t{185}, uint16_t{186}}) {
        auto payload = WitnessPayload(type);
        const std::string expected = ExpectedWitness(payload);
        BOOST_REQUIRE(!expected.empty());

        CMPTransaction exact;
        BOOST_CHECK(Interpret(payload, 200, exact));
        BOOST_CHECK_EQUAL(exact.getReceiver(), expected);
        BOOST_CHECK(exact.getReceiver() != kPreset);

        auto padded = payload;
        padded.resize(60, 0);
        CMPTransaction class_b;
        BOOST_CHECK(Interpret(padded, 200, class_b));
        BOOST_CHECK_EQUAL(class_b.getReceiver(), expected);
    }
}

BOOST_AUTO_TEST_CASE(short_packets_match_v012_and_leave_the_preset_receiver)
{
    for (uint16_t type : {uint16_t{185}, uint16_t{186}}) {
        for (unsigned int size : {0u, 30u, 36u}) {
            auto payload = LegacyPayload(type, 111);
            payload.resize(size);
            CMPTransaction tx;
            BOOST_CHECK(!Interpret(payload, 200, tx));
            // v0.12.0.1 returns before assigning the receiver.
            BOOST_CHECK_EQUAL(tx.getReceiver(), kPreset);
        }
    }
}

BOOST_AUTO_TEST_CASE(witness_active_zero_tail_witness_program)
{
    for (uint16_t type : {uint16_t{185}, uint16_t{186}}) {
        auto payload = WitnessPayload(type);
        for (int i = 0; i < 12; ++i) {
            payload[37 + i] = 0;
        }
        const std::string expected = ExpectedWitness(payload);
        BOOST_REQUIRE(!expected.empty());

        CMPTransaction exact;
        BOOST_CHECK(Interpret(payload, 200, exact));
        BOOST_CHECK_EQUAL(exact.getReceiver(), expected);
        BOOST_CHECK(exact.getReceiver() != ExpectedLegacy(WITNESS_V0_BYTE, payload));
    }
}

BOOST_AUTO_TEST_CASE(witness_active_p2tr_forms_and_rejections)
{
    const XOnlyPubKey key = FreshTaprootKey();
    BOOST_REQUIRE(key.IsFullyValid());

    for (uint16_t type : {uint16_t{185}, uint16_t{186}}) {
        auto payload = TaprootPayload(type, key);
        const std::string expected = ExpectedTaproot(payload);
        BOOST_REQUIRE(!expected.empty());

        CMPTransaction exact;
        BOOST_CHECK(Interpret(payload, 200, exact));
        BOOST_CHECK_EQUAL(exact.getReceiver(), expected);
        BOOST_CHECK(exact.getReceiver() != kPreset);

        auto zero_tail = payload;
        for (int i = 0; i < 12; ++i) {
            zero_tail[37 + i] = 0;
        }
        const std::string zero_expected = ExpectedTaproot(zero_tail);
        CMPTransaction zero_tx;
        if (zero_expected.empty()) {
            BOOST_CHECK(!Interpret(zero_tail, 200, zero_tx));
            BOOST_CHECK(zero_tx.getReceiver().empty());
        } else {
            BOOST_CHECK(Interpret(zero_tail, 200, zero_tx));
            BOOST_CHECK_EQUAL(zero_tx.getReceiver(), zero_expected);
        }

        auto padded = payload;
        padded.resize(60, 0);
        CMPTransaction class_b;
        BOOST_CHECK(Interpret(padded, 200, class_b));
        BOOST_CHECK_EQUAL(class_b.getReceiver(), expected);

        auto short_form = LegacyPayload(type, WITNESS_V1_BYTE);
        CMPTransaction rejected_short;
        BOOST_CHECK(!Interpret(short_form, 200, rejected_short));
        BOOST_CHECK(rejected_short.getReceiver().empty());

        // Padded to 60 bytes, the same bytes are the 49-byte taproot form
        // under Class B padding: the taproot version byte alone selects the
        // 32-byte path, so this decodes as taproot (or not at all, when the
        // resulting x-only key is invalid) -- never as a legacy address.
        auto zero_after_37 = short_form;
        zero_after_37.resize(60, 0);
        const std::string padded_tr_expected = ExpectedTaproot(zero_after_37);
        CMPTransaction padded_tr;
        if (padded_tr_expected.empty()) {
            BOOST_CHECK(!Interpret(zero_after_37, 200, padded_tr));
            BOOST_CHECK(padded_tr.getReceiver().empty());
        } else {
            BOOST_CHECK(Interpret(zero_after_37, 200, padded_tr));
            BOOST_CHECK_EQUAL(padded_tr.getReceiver(), padded_tr_expected);
        }
    }
}

BOOST_AUTO_TEST_CASE(witness_version_non_zero_tails_are_rejected)
{
    for (uint16_t type : {uint16_t{185}, uint16_t{186}}) {
        auto p2wpkh = LegacyPayload(type, WITNESS_V0_BYTE);
        p2wpkh.push_back(0x01);
        CMPTransaction p2wpkh_tx;
        BOOST_CHECK(!Interpret(p2wpkh, 200, p2wpkh_tx));
        BOOST_CHECK(p2wpkh_tx.getReceiver().empty());

        auto p2wsh = WitnessPayload(type);
        p2wsh.resize(60, 0);
        p2wsh[59] = 0x01;
        CMPTransaction p2wsh_tx;
        BOOST_CHECK(!Interpret(p2wsh, 200, p2wsh_tx));
        BOOST_CHECK(p2wsh_tx.getReceiver().empty());

        auto p2tr = TaprootPayload(type, FreshTaprootKey());
        p2tr.resize(60, 0);
        p2tr[59] = 0x01;
        CMPTransaction p2tr_tx;
        BOOST_CHECK(!Interpret(p2tr, 200, p2tr_tx));
        BOOST_CHECK(p2tr_tx.getReceiver().empty());
    }
}

BOOST_AUTO_TEST_CASE(witness_inactive_matches_v012_legacy_decode)
{
    SelectParams(CBaseChainParams::MAIN);
    BOOST_REQUIRE(ConsensusParams().WITNESS_V0_BLOCK == std::numeric_limits<int>::max());
    BOOST_REQUIRE(ConsensusParams().WITNESS_V1_BLOCK == std::numeric_limits<int>::max());

    for (uint16_t type : {uint16_t{185}, uint16_t{186}}) {
        auto payload = LegacyPayload(type, 0);
        const std::string expected = ExpectedLegacy(0, payload);
        BOOST_REQUIRE(!expected.empty());

        for (unsigned int size : {0u, 30u, 36u}) {
            auto short_payload = payload;
            short_payload.resize(size);
            CMPTransaction short_tx;
            BOOST_CHECK(!Interpret(short_payload, 500000, short_tx));
            BOOST_CHECK_EQUAL(short_tx.getReceiver(), kPreset);
        }

        // v0.12.0.1 decodes the legacy hash160 for any size >= 37, including
        // a 49-byte payload and a Class B 60-byte payload with non-zero tail.
        auto sized49 = payload;
        sized49.resize(49, 0x5a);
        CMPTransaction tx49;
        BOOST_CHECK(Interpret(sized49, 500000, tx49));
        BOOST_CHECK_EQUAL(tx49.getReceiver(), expected);

        auto padded = payload;
        padded.resize(60, 0);
        padded[59] = 0x7f;
        CMPTransaction class_b;
        BOOST_CHECK(Interpret(padded, 500000, class_b));
        BOOST_CHECK_EQUAL(class_b.getReceiver(), expected);
        BOOST_CHECK(class_b.getReceiver() != kPreset);

        // v0.12.0.1 HashToAddress accepts only the mainnet pubkey and script
        // version bytes. Every other address_version byte leaves the receiver
        // empty and the packet is invalid, including 0xFF and 0xFE.
        for (int version = 0; version < 256; ++version) {
            auto candidate = LegacyPayload(type, static_cast<unsigned char>(version));
            candidate.resize(60, 0x5a);
            const std::string decoded = ExpectedLegacy(static_cast<unsigned char>(version), candidate);
            CMPTransaction tx;
            const bool accepted = Interpret(candidate, 500000, tx);
            if (version == 0 || version == 5) {
                BOOST_REQUIRE(!decoded.empty());
                BOOST_CHECK(accepted);
                BOOST_CHECK_EQUAL(tx.getReceiver(), decoded);
            } else {
                // This fork's HashToAddress maps 0xFF to P2WPKH. v0.12.0.1
                // does not, and the witness-inactive decoder must reject it.
                BOOST_CHECK(!accepted);
                BOOST_CHECK(tx.getReceiver().empty());
                BOOST_CHECK(tx.getReceiver() != kPreset);
                if (version != WITNESS_V0_BYTE) {
                    BOOST_CHECK(decoded.empty());
                }
            }
        }
    }

    SelectParams(CBaseChainParams::REGTEST);
}

BOOST_AUTO_TEST_CASE(witness_active_p2wsh_zero_tail_is_not_padded_p2wpkh)
{
    // Dexx's ambiguity case: a P2WSH program ending in exactly 12 zero
    // bytes, Class B padded to 60 bytes, must decode as the P2WSH address,
    // not as a padded 20-byte P2WPKH payload.
    for (uint16_t type : {uint16_t{185}, uint16_t{186}}) {
        auto payload = WitnessPayload(type);
        for (int i = 0; i < 12; ++i) {
            payload[37 + i] = 0;
        }
        const std::string expected = ExpectedWitness(payload);
        BOOST_REQUIRE(!expected.empty());

        CMPTransaction exact;
        BOOST_CHECK(Interpret(payload, 200, exact));
        BOOST_CHECK_EQUAL(exact.getReceiver(), expected);
        BOOST_CHECK(exact.getReceiver() != ExpectedLegacy(WITNESS_V0_BYTE, payload));

        auto padded = payload;
        padded.resize(60, 0);
        CMPTransaction class_b;
        BOOST_CHECK(Interpret(padded, 200, class_b));
        BOOST_CHECK_EQUAL(class_b.getReceiver(), expected);
        BOOST_CHECK(class_b.getReceiver() != ExpectedLegacy(WITNESS_V0_BYTE, padded));
    }
}

BOOST_AUTO_TEST_CASE(witness_active_taproot_zero_tail_class_b)
{
    // A taproot program whose last 12 bytes are zero, Class B padded to
    // 60 bytes, still decodes via the 32-byte taproot path.
    for (uint16_t type : {uint16_t{185}, uint16_t{186}}) {
        std::vector<unsigned char> payload;
        std::string expected;
        for (int seed = 1; seed < 256 && expected.empty(); ++seed) {
            payload.assign(49, 0);
            payload[2] = static_cast<unsigned char>(type >> 8);
            payload[3] = static_cast<unsigned char>(type & 0xff);
            payload[7] = 1;
            payload[15] = 1;
            payload[16] = WITNESS_V1_BYTE;
            for (int i = 0; i < 20; ++i) {
                payload[17 + i] = static_cast<unsigned char>(seed + i);
            }
            expected = ExpectedTaproot(payload);
        }
        BOOST_REQUIRE(!expected.empty());

        CMPTransaction exact;
        BOOST_CHECK(Interpret(payload, 200, exact));
        BOOST_CHECK_EQUAL(exact.getReceiver(), expected);

        auto padded = payload;
        padded.resize(60, 0);
        CMPTransaction class_b;
        BOOST_CHECK(Interpret(padded, 200, class_b));
        BOOST_CHECK_EQUAL(class_b.getReceiver(), expected);
        BOOST_CHECK(class_b.getReceiver() != ExpectedLegacy(WITNESS_V1_BYTE, padded));
    }
}

BOOST_AUTO_TEST_CASE(encode_decode_round_trip_witness_forms)
{
    uint160 key_hash;
    unsigned char key_bytes[20];
    for (int i = 0; i < 20; ++i) key_bytes[i] = static_cast<unsigned char>(0x11 + i);
    memcpy(&key_hash, key_bytes, 20);
    uint256 script_hash;
    unsigned char script_bytes[32];
    for (int i = 0; i < 32; ++i) script_bytes[i] = static_cast<unsigned char>(0x41 + i);
    memcpy(&script_hash, script_bytes, 32);

    const std::string p2wpkh = EncodeDestination(WitnessV0KeyHash(key_hash));
    const std::string p2wsh = EncodeDestination(WitnessV0ScriptHash(script_hash));
    const std::string p2tr = EncodeDestination(WitnessV1Taproot(FreshTaprootKey()));
    BOOST_REQUIRE(!p2wpkh.empty());
    BOOST_REQUIRE(!p2wsh.empty());
    BOOST_REQUIRE(!p2tr.empty());

    const std::vector<std::pair<std::string, unsigned char>> cases{
        {p2wpkh, WITNESS_V0_BYTE},
        {p2wsh, WITNESS_V0_BYTE},
        {p2tr, WITNESS_V1_BYTE},
    };
    for (const auto& [address, version_byte] : cases) {
        for (int kind = 0; kind < 2; ++kind) {
            const auto payload = kind == 0 ? CreatePayload_FreezeTokens(1, 1, address)
                                           : CreatePayload_UnfreezeTokens(1, 1, address);
            BOOST_REQUIRE(payload.size() == 37 || payload.size() == 49 || payload.size() == 50);
            BOOST_CHECK_EQUAL(payload[16], version_byte);
            if (address == p2wsh) {
                // The P2WSH form is 50 bytes: the v0 version byte, the
                // 32-byte program, and the form marker at offset 49.
                BOOST_REQUIRE_EQUAL(payload.size(), 50);
                BOOST_CHECK_EQUAL(payload[49], WITNESS_V0_PROGRAM_MARKER);
            }

            CMPTransaction exact;
            BOOST_CHECK(Interpret(payload, 200, exact));
            BOOST_CHECK_EQUAL(exact.getReceiver(), address);

            auto padded = payload;
            padded.resize(60, 0);
            CMPTransaction class_b;
            BOOST_CHECK(Interpret(padded, 200, class_b));
            BOOST_CHECK_EQUAL(class_b.getReceiver(), address);
        }
    }
}

BOOST_AUTO_TEST_CASE(witness_v0_fd_byte_is_never_emitted_or_accepted)
{
    // 0xFD is the reserved witness version 2 byte in the descending
    // allocation (0xFF = v0, 0xFE = v1): the encoder must not emit it for
    // any address type, and the decoder must not accept it as a v0
    // program-type marker.
    uint160 key_hash;
    unsigned char key_bytes[20];
    for (int i = 0; i < 20; ++i) key_bytes[i] = static_cast<unsigned char>(0x21 + i);
    memcpy(&key_hash, key_bytes, 20);
    uint256 script_hash;
    unsigned char script_bytes[32];
    for (int i = 0; i < 32; ++i) script_bytes[i] = static_cast<unsigned char>(0x51 + i);
    memcpy(&script_hash, script_bytes, 32);

    const std::vector<std::string> addresses{
        EncodeDestination(WitnessV0KeyHash(key_hash)),
        EncodeDestination(WitnessV0ScriptHash(script_hash)),
        EncodeDestination(WitnessV1Taproot(FreshTaprootKey())),
    };
    for (const auto& address : addresses) {
        BOOST_REQUIRE(!address.empty());
        for (int kind = 0; kind < 2; ++kind) {
            const auto payload = kind == 0 ? CreatePayload_FreezeTokens(1, 1, address)
                                           : CreatePayload_UnfreezeTokens(1, 1, address);
            BOOST_REQUIRE(payload.size() > 16);
            BOOST_CHECK(payload[16] != 0xFD);
        }
    }

    for (uint16_t type : {uint16_t{185}, uint16_t{186}}) {
        auto legacy_fd = LegacyPayload(type, 0xFD);
        CMPTransaction legacy_tx;
        BOOST_CHECK(!Interpret(legacy_fd, 200, legacy_tx));
        BOOST_CHECK(legacy_tx.getReceiver().empty());

        auto witness_fd = WitnessPayload(type);
        witness_fd[16] = 0xFD;
        CMPTransaction witness_tx;
        BOOST_CHECK(!Interpret(witness_fd, 200, witness_tx));
        BOOST_CHECK(witness_tx.getReceiver().empty());

        auto padded_fd = witness_fd;
        padded_fd.resize(60, 0);
        CMPTransaction padded_tx;
        BOOST_CHECK(!Interpret(padded_fd, 200, padded_tx));
        BOOST_CHECK(padded_tx.getReceiver().empty());
    }
}

BOOST_AUTO_TEST_SUITE_END()
