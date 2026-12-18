#include <omnicore/convert.h>

#include <test/util/setup_common.h>

#include <stdint.h>

#include <cmath>
#include <limits>

#include <boost/test/unit_test.hpp>

using namespace mastercore;

BOOST_FIXTURE_TEST_SUITE(omnicore_rounduint64_tests, BasicTestingSetup)

BOOST_AUTO_TEST_CASE(rounduint64_simple)
{
    const int64_t COIN = 100000000;
    double unit_price = 23.45678923999;
    BOOST_CHECK_EQUAL(2345678924U, rounduint64(COIN * unit_price));
}

BOOST_AUTO_TEST_CASE(rounduint64_whole_units)
{
    BOOST_CHECK_EQUAL(0U, rounduint64(0.0));
    BOOST_CHECK_EQUAL(1U, rounduint64(1.0));
    BOOST_CHECK_EQUAL(2U, rounduint64(2.0));
    BOOST_CHECK_EQUAL(3U, rounduint64(3.0));
}

BOOST_AUTO_TEST_CASE(rounduint64_round_below_point_5)
{    
    BOOST_CHECK_EQUAL(0U, rounduint64(0.49999999));
    BOOST_CHECK_EQUAL(1U, rounduint64(1.49999999));
    BOOST_CHECK_EQUAL(2U, rounduint64(2.49999999));
    BOOST_CHECK_EQUAL(3U, rounduint64(3.49999999));
}

BOOST_AUTO_TEST_CASE(rounduint64_round_point_5)
{    
    BOOST_CHECK_EQUAL(1U, rounduint64(0.5));
    BOOST_CHECK_EQUAL(2U, rounduint64(1.5));
    BOOST_CHECK_EQUAL(3U, rounduint64(2.5));
    BOOST_CHECK_EQUAL(4U, rounduint64(3.5));
}

BOOST_AUTO_TEST_CASE(rounduint64_round_over_point_5)
{    
    BOOST_CHECK_EQUAL(1U, rounduint64(0.50000001));
    BOOST_CHECK_EQUAL(2U, rounduint64(1.50000001));
    BOOST_CHECK_EQUAL(3U, rounduint64(2.50000001));
    BOOST_CHECK_EQUAL(4U, rounduint64(3.50000001));
}

BOOST_AUTO_TEST_CASE(rounduint64_limits)
{    
    BOOST_CHECK_EQUAL( // 1 byte signed
            127U,
            rounduint64(127.0));
    BOOST_CHECK_EQUAL( // 1 byte unsigned
            255U,
            rounduint64(255.0));
    BOOST_CHECK_EQUAL( // 2 byte signed
            32767U,
            rounduint64(32767.0));
    BOOST_CHECK_EQUAL( // 2 byte unsigned
            65535U,
            rounduint64(65535.0));
    BOOST_CHECK_EQUAL( // 4 byte signed
            2147483647U,
            rounduint64(2147483647.0));
    BOOST_CHECK_EQUAL( // 4 byte unsigned
            4294967295U,
            rounduint64(4294967295.0L));
    // 2^63 - 1 is only exactly representable if long double has a mantissa
    // of at least 64 bits (e.g. x87 80-bit extended precision). On platforms
    // where long double is the same as double (53 bits, e.g. Apple arm64 or
    // MSVC), the literal is rounded to 2^63 before rounduint64() is called, so
    // this check cannot hold there. Skip only this check on such platforms.
    if (std::numeric_limits<long double>::digits >= 64) {
        BOOST_CHECK_EQUAL( // 8 byte signed
                9223372036854775807U,
                rounduint64(9223372036854775807.0L));
    } else {
        BOOST_TEST_MESSAGE("Skipping 8 byte signed limit check: long double has only "
                           << std::numeric_limits<long double>::digits << " mantissa bits");
    }
    if (std::numeric_limits<long double>::digits >= 64) {
        BOOST_CHECK_EQUAL( // 8 byte unsigned
                18446744073709551615U,
                rounduint64(18446744073709551615.0L));
    } else {
        // 2^64 - 1 is not representable with fewer than 64 mantissa bits:
        // the literal rounds to 2^64, which is out of range for uint64_t,
        // and converting it to uint64_t is undefined behavior. Check the
        // largest exactly representable integer, 2^digits, instead, so the
        // top of the representable range is still covered on such platforms.
        const int digits = std::numeric_limits<long double>::digits;
        BOOST_CHECK_EQUAL( // largest exactly representable integer
                static_cast<uint64_t>(1) << digits,
                rounduint64(ldexpl(1.0L, digits)));
    }
}

BOOST_AUTO_TEST_CASE(rounduint64_types)
{
    BOOST_CHECK_EQUAL(
            rounduint64(static_cast<float>(1.23456789)),
            rounduint64(static_cast<float>(1.23456789)));
    BOOST_CHECK_EQUAL(
            rounduint64(static_cast<float>(1.23456789)),
            rounduint64(static_cast<double>(1.23456789)));
    BOOST_CHECK_EQUAL(
            rounduint64(static_cast<float>(1.23456789)),
            rounduint64(static_cast<long double>(1.23456789)));
    BOOST_CHECK_EQUAL(
            rounduint64(static_cast<double>(1.23456789)),
            rounduint64(static_cast<double>(1.23456789)));
    BOOST_CHECK_EQUAL(
            rounduint64(static_cast<double>(1.23456789)),
            rounduint64(static_cast<long double>(1.23456789)));
    BOOST_CHECK_EQUAL(
            rounduint64(static_cast<long double>(1.23456789)),
            rounduint64(static_cast<long double>(1.23456789)));
}

BOOST_AUTO_TEST_CASE(rounduint64_promotion)
{
    BOOST_CHECK_EQUAL(42U, rounduint64(static_cast<int8_t>(42)));
    BOOST_CHECK_EQUAL(42U, rounduint64(static_cast<uint8_t>(42)));
    BOOST_CHECK_EQUAL(42U, rounduint64(static_cast<int16_t>(42)));    
    BOOST_CHECK_EQUAL(42U, rounduint64(static_cast<uint16_t>(42)));
    BOOST_CHECK_EQUAL(42U, rounduint64(static_cast<int32_t>(42)));
    BOOST_CHECK_EQUAL(42U, rounduint64(static_cast<uint32_t>(42)));
    BOOST_CHECK_EQUAL(42U, rounduint64(static_cast<int64_t>(42)));    
    BOOST_CHECK_EQUAL(42U, rounduint64(static_cast<uint64_t>(42)));
    BOOST_CHECK_EQUAL(42U, rounduint64(static_cast<float>(42)));
    BOOST_CHECK_EQUAL(42U, rounduint64(static_cast<double>(42)));
    BOOST_CHECK_EQUAL(42U, rounduint64(static_cast<long double>(42)));
}

BOOST_AUTO_TEST_CASE(rounduint64_absolute)
{
    BOOST_CHECK_EQUAL(
            rounduint64(-128.0f),
            rounduint64(128.0f));
    BOOST_CHECK_EQUAL(
            rounduint64(-32768.0),
            rounduint64(32768.0));
    BOOST_CHECK_EQUAL(
            rounduint64(-65536.0),
            rounduint64(65536.0));
    BOOST_CHECK_EQUAL(
            rounduint64(-2147483648.0L),
            rounduint64(2147483648.0L));
    BOOST_CHECK_EQUAL(            
            rounduint64(-4294967296.0L),
            rounduint64(4294967296.0L));
    BOOST_CHECK_EQUAL(
            rounduint64(-9223372036854775807.0L),
            rounduint64(9223372036854775807.0L));
}

BOOST_AUTO_TEST_CASE(rounduint64_special_cases)
{    
    BOOST_CHECK_EQUAL(0U, rounduint64(static_cast<double>(0.49999999999999994)));
    BOOST_CHECK_EQUAL(2147483648U, rounduint64(static_cast<int32_t>(-2147483647-1)));
}


BOOST_AUTO_TEST_SUITE_END()
