#include <omnicore/dex.h>
#include <omnicore/mdex.h>
#include <omnicore/omnicore.h>
#include <omnicore/rules.h>
#include <omnicore/sp.h>
#include <omnicore/tally.h>

#include <test/util/setup_common.h>

#include <boost/test/unit_test.hpp>

#include <limits>
#include <stdint.h>
#include <string>

using mastercore::calculateDExPurchase;

BOOST_FIXTURE_TEST_SUITE(omnicore_dex_purchase_tests, TestingSetup)

BOOST_AUTO_TEST_CASE(purchase_amount_exact)
{
    const int64_t MAX = 9223372036854775807LL;

    BOOST_CHECK_EQUAL(0, calculateDExPurchase(1, 1, 0));
    BOOST_CHECK_EQUAL(1, calculateDExPurchase(1, 1, 1));
    BOOST_CHECK_EQUAL(2, calculateDExPurchase(4, 8, 4));
    BOOST_CHECK_EQUAL(3, calculateDExPurchase(9, 9, 3));
    BOOST_CHECK_EQUAL(7, calculateDExPurchase(MAX, MAX, 7));
    BOOST_CHECK_EQUAL(MAX, calculateDExPurchase(MAX, 1, 1));
    BOOST_CHECK_EQUAL(MAX, calculateDExPurchase(MAX, MAX, MAX));
}

BOOST_AUTO_TEST_CASE(purchase_amount_ladder)
{
    const int64_t MAX = 9223372036854775807LL;

    BOOST_CHECK_EQUAL(1, calculateDExPurchase(MAX, MAX, 1));
    BOOST_CHECK_EQUAL(10, calculateDExPurchase(MAX, MAX, 10));
    BOOST_CHECK_EQUAL(100, calculateDExPurchase(MAX, MAX, 100));
    BOOST_CHECK_EQUAL(1000, calculateDExPurchase(MAX, MAX, 1000));
    BOOST_CHECK_EQUAL(10000, calculateDExPurchase(MAX, MAX, 10000));
    BOOST_CHECK_EQUAL(100000L, calculateDExPurchase(MAX, MAX, 100000L));
    BOOST_CHECK_EQUAL(1000000L, calculateDExPurchase(MAX, MAX, 1000000L));
    BOOST_CHECK_EQUAL(10000000L, calculateDExPurchase(MAX, MAX, 10000000L));
    BOOST_CHECK_EQUAL(100000000L, calculateDExPurchase(MAX, MAX, 100000000L));
    BOOST_CHECK_EQUAL(1000000000L, calculateDExPurchase(MAX, MAX, 1000000000L));
    BOOST_CHECK_EQUAL(10000000000LL, calculateDExPurchase(MAX, MAX, 10000000000LL));
    BOOST_CHECK_EQUAL(100000000000LL, calculateDExPurchase(MAX, MAX, 100000000000LL));
    BOOST_CHECK_EQUAL(1000000000000LL, calculateDExPurchase(MAX, MAX, 1000000000000LL));
    BOOST_CHECK_EQUAL(10000000000000LL, calculateDExPurchase(MAX, MAX, 10000000000000LL));
    BOOST_CHECK_EQUAL(100000000000000LL, calculateDExPurchase(MAX, MAX, 100000000000000LL));
    BOOST_CHECK_EQUAL(1000000000000000LL, calculateDExPurchase(MAX, MAX, 1000000000000000LL));
    BOOST_CHECK_EQUAL(10000000000000000LL, calculateDExPurchase(MAX, MAX, 10000000000000000LL));
    BOOST_CHECK_EQUAL(100000000000000000LL, calculateDExPurchase(MAX, MAX, 100000000000000000LL));
    BOOST_CHECK_EQUAL(1000000000000000000LL, calculateDExPurchase(MAX, MAX, 1000000000000000000LL));
    BOOST_CHECK_EQUAL(2345678901234567890LL, calculateDExPurchase(MAX, MAX, 2345678901234567890LL));
    BOOST_CHECK_EQUAL(3333333333333333333LL, calculateDExPurchase(MAX, MAX, 3333333333333333333LL));
    BOOST_CHECK_EQUAL(4008001500160023042LL, calculateDExPurchase(MAX, MAX, 4008001500160023042LL));
    BOOST_CHECK_EQUAL(5000000000000000001LL, calculateDExPurchase(MAX, MAX, 5000000000000000001LL));
    BOOST_CHECK_EQUAL(6777677767776777677LL, calculateDExPurchase(MAX, MAX, 6777677767776777677LL));
    BOOST_CHECK_EQUAL(7107297387477567653LL, calculateDExPurchase(MAX, MAX, 7107297387477567653LL));
    BOOST_CHECK_EQUAL(8999999999999999999LL, calculateDExPurchase(MAX, MAX, 8999999999999999999LL));
    BOOST_CHECK_EQUAL(9111111111111111111LL, calculateDExPurchase(MAX, MAX, 9111111111111111111LL));
}

BOOST_AUTO_TEST_CASE(purchase_amount_fraction)
{
    BOOST_CHECK_EQUAL(10, calculateDExPurchase(17, 13, 7));
    BOOST_CHECK_EQUAL(14, calculateDExPurchase(19, 11, 8));
    BOOST_CHECK_EQUAL(100000000000000000LL, calculateDExPurchase(200000000000000000LL, 1000000000000000000LL, 499999999999999999LL));
    BOOST_CHECK_EQUAL(100000000000000001LL, calculateDExPurchase(200000000000000001LL, 1000000000000000000LL, 500000000000000000LL));
}

BOOST_AUTO_TEST_CASE(overflow_protection)
{
    const int64_t MAX = std::numeric_limits<int64_t>::max();
    const int64_t MIN = std::numeric_limits<int64_t>::min();

    BOOST_CHECK_EQUAL(0, calculateDExPurchase(100000000, 10000, 0));
    BOOST_CHECK_EQUAL(0, calculateDExPurchase(0, 10000, 100));
    BOOST_CHECK_EQUAL(0, calculateDExPurchase(100000000, 0, 100));
    BOOST_CHECK_EQUAL(0, calculateDExPurchase(100000000, -1, 100));
    BOOST_CHECK_EQUAL(0, calculateDExPurchase(100000000, MIN, 100));
    BOOST_CHECK_EQUAL(0, calculateDExPurchase(-1, 100, 100));
    BOOST_CHECK_EQUAL(0, calculateDExPurchase(100, 100, -1));

    // Overpaying 1000 BTC for 1 OMNI priced at 1 sat computes 10^19 > INT64_MAX;
    // must clamp to INT64_MAX instead of hitting ConvertTo64's assert().
    BOOST_CHECK_EQUAL(MAX, calculateDExPurchase(100000000LL, 1, 100000000000LL));
    BOOST_CHECK_EQUAL(MAX, calculateDExPurchase(MAX, 1, 2));
    BOOST_CHECK_EQUAL(MAX, calculateDExPurchase(4611686018427387904LL, 2, 4));
    BOOST_CHECK_EQUAL(MAX, calculateDExPurchase(MAX, MAX - 1, MAX));
}

BOOST_AUTO_TEST_CASE(dex_offer_and_payment_bounds)
{
    using namespace mastercore;

    const int TEST_BLOCK = 450000;
    const std::string seller = "1DExPayBoundsSeller11111111111111";
    const std::string buyer = "1DExPayBoundsBuyer111111111111111";
    const std::string key = STR_ACCEPT_ADDR_PROP_ADDR_COMBO(seller, buyer, OMNI_PROPERTY_MSC);
    BOOST_REQUIRE(IsFeatureActivated(FEATURE_DEXMATH, TEST_BLOCK));

    // Ensure clean starting state for seller/buyer
    my_offers.erase(STR_SELLOFFER_ADDR_PROP_COMBO(seller, OMNI_PROPERTY_MSC));
    my_accepts.erase(key);
    const int64_t prevSellerBal = GetTokenBalance(seller, OMNI_PROPERTY_MSC, BALANCE);
    const int64_t prevSellerRes = GetTokenBalance(seller, OMNI_PROPERTY_MSC, ACCEPT_RESERVE);
    const int64_t prevBuyerBal = GetTokenBalance(buyer, OMNI_PROPERTY_MSC, BALANCE);
    if (prevSellerBal) update_tally_map(seller, OMNI_PROPERTY_MSC, -prevSellerBal, BALANCE);
    if (prevSellerRes) update_tally_map(seller, OMNI_PROPERTY_MSC, -prevSellerRes, ACCEPT_RESERVE);
    if (prevBuyerBal) update_tally_map(buyer, OMNI_PROPERTY_MSC, -prevBuyerBal, BALANCE);

    BOOST_REQUIRE(update_tally_map(seller, OMNI_PROPERTY_MSC, 1000, BALANCE));
    for (int64_t badDesired : {int64_t{0}, int64_t{-1}, std::numeric_limits<int64_t>::min()}) {
        BOOST_CHECK_EQUAL(
            DEx_offerCreate(seller, OMNI_PROPERTY_MSC, 100, TEST_BLOCK, badDesired, 1, 10, uint256()),
            (DEX_ERROR_SELLOFFER - 101));
        BOOST_CHECK(!DEx_offerExists(seller, OMNI_PROPERTY_MSC));
    }
    BOOST_CHECK_EQUAL(GetTokenBalance(seller, OMNI_PROPERTY_MSC, BALANCE), 1000);
    // Before FEATURE_DEXMATH, amountDesired == 0 is still rejected, while
    // wrapped negative amountDesired preserves historical legacy acceptance.
    const int oldDexMathBlock = ConsensusParams().DEXMATH_FEATURE_BLOCK;
    MutableConsensusParams().DEXMATH_FEATURE_BLOCK = TEST_BLOCK + 100;
    BOOST_REQUIRE(!IsFeatureActivated(FEATURE_DEXMATH, TEST_BLOCK));
    BOOST_CHECK_EQUAL(
        DEx_offerCreate(seller, OMNI_PROPERTY_MSC, 100, TEST_BLOCK, 0, 1, 10, uint256()),
        (DEX_ERROR_SELLOFFER - 101));
    BOOST_CHECK_EQUAL(
        DEx_offerCreate(seller, OMNI_PROPERTY_MSC, 100, TEST_BLOCK, -1, 1, 10, uint256()),
        0);
    BOOST_CHECK(DEx_offerExists(seller, OMNI_PROPERTY_MSC));
    BOOST_CHECK_EQUAL(DEx_offerDestroy(seller, OMNI_PROPERTY_MSC), 0);
    MutableConsensusParams().DEXMATH_FEATURE_BLOCK = oldDexMathBlock;

    BOOST_REQUIRE(update_tally_map(seller, OMNI_PROPERTY_MSC, -1000, BALANCE));

    // Zero or negative BTC_desired_original must return DEX_ERROR_PAYMENT -2
    // instead of aborting in ConvertTo256:
    for (int64_t badDesired : {int64_t{0}, int64_t{-1}, std::numeric_limits<int64_t>::min()}) {
        my_accepts.erase(key);
        CMPAccept badAccept(100000000, TEST_BLOCK, 10, OMNI_PROPERTY_MSC, 100000000, badDesired, uint256());
        my_accepts.insert(std::make_pair(key, badAccept));
        BOOST_CHECK_EQUAL(DEx_payment(uint256(), 0, seller, buyer, 1000, TEST_BLOCK), (DEX_ERROR_PAYMENT - 2));
        my_accepts.erase(key);
    }

    // Overpaying 1000 BTC for 1 OMNI priced at 1 sat must clamp cleanly to the
    // accept's remaining amount instead of aborting in ConvertTo64:
    BOOST_REQUIRE(update_tally_map(seller, OMNI_PROPERTY_MSC, 100000000, ACCEPT_RESERVE));
    CMPAccept accept(100000000, TEST_BLOCK, 10, OMNI_PROPERTY_MSC, 100000000, 1, uint256());
    my_accepts.insert(std::make_pair(key, accept));

    uint64_t nAmended = 0;
    BOOST_CHECK_EQUAL(DEx_payment(uint256(), 0, seller, buyer, 100000000000LL, TEST_BLOCK, &nAmended), 0);
    BOOST_CHECK_EQUAL(nAmended, 100000000ULL);
    BOOST_CHECK_EQUAL(GetTokenBalance(seller, OMNI_PROPERTY_MSC, ACCEPT_RESERVE), 0);
    BOOST_CHECK_EQUAL(GetTokenBalance(buyer, OMNI_PROPERTY_MSC, BALANCE), 100000000);
    BOOST_CHECK(!DEx_acceptExists(seller, OMNI_PROPERTY_MSC, buyer));

    // Clean up modified tallies
    BOOST_REQUIRE(update_tally_map(buyer, OMNI_PROPERTY_MSC, -100000000, BALANCE));
}

BOOST_AUTO_TEST_CASE(metadex_display_unit_price_overflow)
{
    const int64_t MAX = std::numeric_limits<int64_t>::max();
    BOOST_REQUIRE(mastercore::isPropertyDivisible(OMNI_PROPERTY_USDT));

    // Regular divisible values remain unchanged:
    BOOST_CHECK_EQUAL("1.00000000",
        CMPMetaDEx("1Seller", 395000, OMNI_PROPERTY_USDT, 1, OMNI_PROPERTY_MSC, 1, uint256(), 0, 1).displayUnitPrice());
    BOOST_CHECK_EQUAL("0.33333334",
        CMPMetaDEx("1Seller", 395000, OMNI_PROPERTY_USDT, 3, OMNI_PROPERTY_MSC, 1, uint256(), 0, 1).displayUnitPrice());
    BOOST_CHECK_EQUAL("0.00000001",
        CMPMetaDEx("1Seller", 395000, OMNI_PROPERTY_USDT, 100000000, OMNI_PROPERTY_MSC, 1, uint256(), 0, 1).displayUnitPrice());
    BOOST_CHECK_EQUAL("0.00000000",
        CMPMetaDEx("1Seller", 395000, OMNI_PROPERTY_USDT, 100000001, OMNI_PROPERTY_MSC, 1, uint256(), 0, 1).displayUnitPrice());
    BOOST_CHECK_EQUAL("92233720368.54775807",
        CMPMetaDEx("1Seller", 395000, OMNI_PROPERTY_USDT, 100000000, OMNI_PROPERTY_MSC, MAX, uint256(), 0, 1).displayUnitPrice());

    // Exact INT64_MAX + 1 boundary and MAX_INT_8_BYTES for divisible property:
    // previously aborted with assert(rangeInt64(result)) in xToRoundUpInt64.
    BOOST_CHECK_EQUAL("92233720368.54775808",
        CMPMetaDEx("1Seller", 395000, OMNI_PROPERTY_USDT, 50000000, OMNI_PROPERTY_MSC, 4611686018427387904LL, uint256(), 0, 1).displayUnitPrice());
    BOOST_CHECK_EQUAL("9223372036854775807.00000000",
        CMPMetaDEx("1Seller", 395000, OMNI_PROPERTY_USDT, 1, OMNI_PROPERTY_MSC, MAX, uint256(), 0, 1).displayUnitPrice());
    BOOST_CHECK_EQUAL("3074457345618258602.33333334",
        CMPMetaDEx("1Seller", 395000, OMNI_PROPERTY_USDT, 3, OMNI_PROPERTY_MSC, MAX, uint256(), 0, 1).displayUnitPrice());
    BOOST_CHECK_EQUAL("9223372036854775807.00000000",
        CMPMetaDEx("1Seller", 395000, OMNI_PROPERTY_MSC, MAX, OMNI_PROPERTY_USDT, 1, uint256(), 0, 1).displayUnitPrice());
}

BOOST_AUTO_TEST_SUITE_END()
