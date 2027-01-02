#include <omnicore/createpayload.h>
#include <omnicore/dbspinfo.h>
#include <omnicore/nftdb.h>
#include <omnicore/omnicore.h>
#include <omnicore/pending.h>
#include <omnicore/rules.h>
#include <omnicore/sp.h>
#include <omnicore/tx.h>
#include <omnicore/validationinterface.h>

#include <stdint.h>
#include <string>
#include <utility>

#include <test/util/setup_common.h>

#include <boost/test/unit_test.hpp>

using namespace mastercore;

BOOST_FIXTURE_TEST_SUITE(omnicore_nftdb_tests, BasicTestingSetup)

BOOST_AUTO_TEST_CASE(nftdb_test_sequence)
{
    std::unique_ptr<CMPNonFungibleTokensDB> UITDb{new CMPNonFungibleTokensDB(gArgs.GetDataDirNet() / "OMNI_nftdb", true)};

    /* Test A:
     * - Create 1000 tokens of prop 50 and assign them to address 'Alice'
     * - Check that returned range is 1,1000
     * - Check that the owner of token ID 1 of prop 50 is address 'Alice'
     * - Check that the owner of token ID 1000 of prop 50 is address 'Alice'
     * - Check that the owner of token ID 454 of prop 50 is address 'Alice'
     * - Check that range of token IDs is not negative
     */
    std::pair<int64_t, int64_t> testA = UITDb->CreateNonFungibleTokens(50, 1000, "Alice", "");
    BOOST_CHECK_EQUAL(1, testA.first);
    BOOST_CHECK_EQUAL(1000, testA.second);
    BOOST_CHECK_EQUAL("Alice", UITDb->GetNonFungibleTokenValueInRange(50, 1, 1000));
    BOOST_CHECK_EQUAL("Alice", UITDb->GetNonFungibleTokenValue(50, 1000, NonFungibleStorage::RangeIndex));
    BOOST_CHECK_EQUAL("Alice", UITDb->GetNonFungibleTokenValue(50, 454, NonFungibleStorage::RangeIndex));

    std::pair<int64_t, int64_t> testA1 = UITDb->CreateNonFungibleTokens(50, -1001, "Bob", "");
    BOOST_CHECK_EQUAL(0, testA1.first);
    BOOST_CHECK_EQUAL(0, testA1.second);

    /* Test B:
     * - Create another 1000 tokens of prop 50 and assign them to address 'Alice'
     * - Check that the returned range is 1001,2000
     * - Check that the owner of token ID 1001 of prop 50 is address 'Alice'
     * - Check that the owner of token ID 2000 of prop 50 is address 'Alice'
     * - Check that the ranges were merged and address 'Alice' owns a contigous range 1-2000
     */
    std::pair<int64_t, int64_t> testB = UITDb->CreateNonFungibleTokens(50, 1000, "Alice", "");
    BOOST_CHECK_EQUAL(1001, testB.first);
    BOOST_CHECK_EQUAL(2000, testB.second);
    BOOST_CHECK_EQUAL("Alice", UITDb->GetNonFungibleTokenValueInRange(50, 1001, 2000));

    /* Test C:
     * - Create another 1000 tokens of prop 50 and assign them to address 'Bob'
     * - Check that the returned range is 2001,3000
     * - Check that the owner of token ID 2001 of prop 50 is address 'Bob'
     * - Check that the owner of token ID 3000 of prop 50 is address 'Bob'
     * - Check that the ranges were not merged (check token ID 2000-2001 is not a contiguous range)
     */
    std::pair<int64_t, int64_t> testC = UITDb->CreateNonFungibleTokens(50, 1000, "Bob", "");
    BOOST_CHECK_EQUAL(3000, testC.second);
    BOOST_CHECK_EQUAL(2001, testC.first);
    BOOST_CHECK_EQUAL("Bob", UITDb->GetNonFungibleTokenValueInRange(50, 2001, 3000));
    BOOST_CHECK(UITDb->GetNonFungibleTokenValueInRange(50, 2000, 2001).empty());

    /* Test D:
     * - Move the entire token range 2001 to 3000 of prop 50 from address 'Bob' to address 'Charles'
     * - Check that the move was successful
     * - Check that the owner of token ID 2001 of prop 50 is address 'Charles'
     * - Check that the owner of token ID 3000 of prop 50 is address 'Charles'
     */
    BOOST_CHECK(UITDb->MoveNonFungibleTokens(50, 2001, 3000, "Bob", "Charles"));
    BOOST_CHECK_EQUAL("Charles", UITDb->GetNonFungibleTokenValueInRange(50, 2001, 3000));

    /* Test E:
     * - Create another 1000 tokens of prop 50 and assign them to address 'David'
     * - Check that the returned range is 3001,4000
     * - Check that the owner of token ID 3001 of ptop 50 is address 'David'
     * - Check that the owner of token ID 4000 of prop 50 is address 'David'
     * - Check that the ranges were not merged (check token ID 3000-3001 is not a contiguous range)
     * - Move the entire token range 3001-4000 of prop 50 from address 'David' to address 'Charles'
     * - Check that the move was successful
     * - Check that the owner of token ID 3001 of prop 50 is now address 'Charles'
     * - Check that the owner of token ID 4000 of prop 50 is now address 'Charles'
     * - Check that the ranges were merged (check token ID 3000-3001 is a contiguous range)
     */
    std::pair<int64_t, int64_t> testE = UITDb->CreateNonFungibleTokens(50, 1000, "David", "");
    BOOST_CHECK_EQUAL(3001, testE.first);
    BOOST_CHECK_EQUAL(4000, testE.second);
    BOOST_CHECK_EQUAL("David", UITDb->GetNonFungibleTokenValueInRange(50, 3001, 4000));
    BOOST_CHECK(UITDb->GetNonFungibleTokenValueInRange(50, 3000, 3001).empty());
    BOOST_CHECK(UITDb->MoveNonFungibleTokens(50, 3001, 4000, "David", "Charles"));
    BOOST_CHECK_EQUAL("Charles", UITDb->GetNonFungibleTokenValueInRange(50, 3001, 4000));

    /* Test F:
     * - Check that the owner of token ID 500 of prop 50 is 'Alice'
     * - Move the individual non-fungible token 500 of prop 50 from 'Alice' to 'Bob'
     * - Check that the move was successful
     * - Check that the owner of token ID 500 of prop 50 is 'Bob'
     * - TODO: Check that address 'Alice' now owns 1-499 and 501-2000 via dump
     * - TODO: Check that address 'Bob' now owns 500 and 2001-3000 via dump
     */
    BOOST_CHECK_EQUAL("Alice", UITDb->GetNonFungibleTokenValue(50, 500, NonFungibleStorage::RangeIndex));
    BOOST_CHECK(UITDb->MoveNonFungibleTokens(50, 500, 500, "Alice", "Bob"));
    BOOST_CHECK_EQUAL("Bob", UITDb->GetNonFungibleTokenValue(50, 500, NonFungibleStorage::RangeIndex));

    /* Test G:
     * - Check that the owner of token ID 2300 of prop 50 is 'Charles'
     * - Check that the owner of token ID 2400 of prop 50 is 'Charles'
     * - Check that the range 2300-2400 is contiguous
     * - Move the range of tokens 2300-2400 of prop 50 from 'Charles' to 'Bob'
     * - Check that the move was successful
     * - Check that the owner of token ID 2300 of prop 50 is 'Bob'
     * - Check that the owner of token ID 2400 of prop 50 is 'Bob'
     * - Check that the range 2300-2400 is contiguous
     */
    BOOST_CHECK_EQUAL("Charles", UITDb->GetNonFungibleTokenValueInRange(50, 2300, 2400));
    BOOST_CHECK(UITDb->MoveNonFungibleTokens(50, 2300, 2400, "Charles", "Bob"));
    BOOST_CHECK_EQUAL("Bob", UITDb->GetNonFungibleTokenValueInRange(50, 2300, 2400));
}

BOOST_AUTO_TEST_CASE(nftdb_change_data_overlap_and_max_id)
{
    std::unique_ptr<CMPNonFungibleTokensDB> UITDb{new CMPNonFungibleTokensDB(gArgs.GetDataDirNet() / "OMNI_nftdb_overlap", true)};

    // Setting HolderData on [5..7] then overwriting [1..10] (with a gap at 1..4) must replace [5..7].
    UITDb->CreateNonFungibleTokens(51, 10, "Alice", "grant");
    BOOST_CHECK(UITDb->ChangeNonFungibleTokenData(51, 5, 7, "old", NonFungibleStorage::HolderData));
    BOOST_CHECK_EQUAL("old", UITDb->GetNonFungibleTokenValue(51, 6, NonFungibleStorage::HolderData));

    BOOST_CHECK(UITDb->ChangeNonFungibleTokenData(51, 1, 10, "new", NonFungibleStorage::HolderData));
    BOOST_CHECK_EQUAL("new", UITDb->GetNonFungibleTokenValue(51, 1, NonFungibleStorage::HolderData));
    BOOST_CHECK_EQUAL("new", UITDb->GetNonFungibleTokenValue(51, 5, NonFungibleStorage::HolderData));
    BOOST_CHECK_EQUAL("new", UITDb->GetNonFungibleTokenValue(51, 6, NonFungibleStorage::HolderData));
    BOOST_CHECK_EQUAL("new", UITDb->GetNonFungibleTokenValue(51, 7, NonFungibleStorage::HolderData));
    BOOST_CHECK_EQUAL("new", UITDb->GetNonFungibleTokenValue(51, 10, NonFungibleStorage::HolderData));

    // Boundary check at INT64_MAX must not overflow signed int64_t.
    const int64_t maxId = std::numeric_limits<int64_t>::max();
    std::pair<int64_t, int64_t> maxRange = UITDb->CreateNonFungibleTokens(52, maxId, "Alice", "max");
    BOOST_CHECK_EQUAL(1, maxRange.first);
    BOOST_CHECK_EQUAL(maxId, maxRange.second);
    BOOST_CHECK(UITDb->ChangeNonFungibleTokenData(52, maxId, maxId, "edge", NonFungibleStorage::IssuerData));
    BOOST_CHECK_EQUAL("edge", UITDb->GetNonFungibleTokenValue(52, maxId, NonFungibleStorage::IssuerData));
    BOOST_CHECK(UITDb->MoveNonFungibleTokens(52, maxId, maxId, "Alice", "Bob"));
    BOOST_CHECK_EQUAL("Bob", UITDb->GetNonFungibleTokenValue(52, maxId, NonFungibleStorage::RangeIndex));
}

BOOST_AUTO_TEST_CASE(nftdb_bigendian_range_order_and_all_properties_prefix)
{
    std::unique_ptr<CMPNonFungibleTokensDB> UITDb{new CMPNonFungibleTokensDB(gArgs.GetDataDirNet() / "OMNI_nftdb_order", true)};

    // Create ranges crossing 1-byte and 2-byte boundaries: [1..255], [256..300], [301..1000].
    // Little-endian key serialization would sort 256 (0x0001...) before 1 (0x0100...).
    UITDb->CreateNonFungibleTokens(53, 255, "Alice", "a");
    UITDb->CreateNonFungibleTokens(53, 45, "Bob", "b");
    UITDb->CreateNonFungibleTokens(53, 700, "Alice", "c");
    UITDb->CreateNonFungibleTokens(54, 10, "Alice", "d");
    // Persist rollback ('H') records in the same DB so propertyId == 0 iteration exercises prefix bounding.
    UITDb->WriteBlockCache(100, false);

    auto ranges53 = UITDb->GetNonFungibleTokenRanges(53);
    BOOST_REQUIRE_EQUAL(ranges53.size(), 3U);
    BOOST_CHECK_EQUAL(ranges53[0].first, "Alice");
    BOOST_CHECK_EQUAL(ranges53[0].second.first, 1);
    BOOST_CHECK_EQUAL(ranges53[0].second.second, 255);
    BOOST_CHECK_EQUAL(ranges53[1].first, "Bob");
    BOOST_CHECK_EQUAL(ranges53[1].second.first, 256);
    BOOST_CHECK_EQUAL(ranges53[1].second.second, 300);
    BOOST_CHECK_EQUAL(ranges53[2].first, "Alice");
    BOOST_CHECK_EQUAL(ranges53[2].second.first, 301);
    BOOST_CHECK_EQUAL(ranges53[2].second.second, 1000);

    auto aliceAll = UITDb->GetAddressNonFungibleTokens(0, "Alice");
    BOOST_REQUIRE_EQUAL(aliceAll.size(), 2U);
    BOOST_REQUIRE_EQUAL(aliceAll[53].size(), 2U);
    BOOST_CHECK_EQUAL(aliceAll[53][0].first, 1);
    BOOST_CHECK_EQUAL(aliceAll[53][0].second, 255);
    BOOST_CHECK_EQUAL(aliceAll[53][1].first, 301);
    BOOST_CHECK_EQUAL(aliceAll[53][1].second, 1000);
    BOOST_REQUIRE_EQUAL(aliceAll[54].size(), 1U);
    BOOST_CHECK_EQUAL(aliceAll[54][0].first, 1);
    BOOST_CHECK_EQUAL(aliceAll[54][0].second, 10);

    // Rollback using stored 'H' records must still undo block 100 cleanly.
    UITDb->RollBackAboveBlock(100);
    BOOST_CHECK(UITDb->GetNonFungibleTokenRanges(53).empty());
    BOOST_CHECK(UITDb->GetAddressNonFungibleTokens(0, "Alice").empty());
}

BOOST_AUTO_TEST_CASE(send_nonfungible_ignores_pending_balance)
{
    const int oldNftBlock = ConsensusParams().MSC_NONFUNGIBLE_BLOCK;
    const bool createdVi = !omniValidationInterface;
    if (createdVi) {
        omniValidationInterface = std::make_shared<COmniValidationInterface>();
    }
    CMPSPInfo* oldSpInfo = pDbSpInfo;
    CMPNonFungibleTokensDB* oldNftDb = pDbNFT;
    pDbSpInfo = new CMPSPInfo(gArgs.GetDataDirNet() / "OMNI_spinfo_nft_pending_test", true);
    pDbNFT = new CMPNonFungibleTokensDB(gArgs.GetDataDirNet() / "OMNI_nftdb_pending_test", true);
    MutableConsensusParams().MSC_NONFUNGIBLE_BLOCK = 0;

    const std::string sender{"1AuthorSendNftConfirmedBalanceTest"};
    const std::string receiver{"1RecvSendNftConfirmedBalanceTest00"};
    const int blockHeight = 500000;

    CMPSPInfo::Entry sp;
    sp.issuer = sender;
    sp.prop_type = MSC_PROPERTY_TYPE_NONFUNGIBLE;
    sp.manual = true;
    sp.unique = true;
    sp.name = "NFTTest";
    const uint32_t propertyId = pDbSpInfo->putSP(OMNI_PROPERTY_MSC, sp, blockHeight);
    BOOST_REQUIRE(propertyId > 0);
    BOOST_REQUIRE(update_tally_map(sender, propertyId, 1, BALANCE));
    auto range = pDbNFT->CreateNonFungibleTokens(propertyId, 1, sender, "meta");
    BOOST_REQUIRE_EQUAL(range.first, 1);

    // Simulate an unrelated unconfirmed SendNonFungible in mempool (e.g. an RBF'd tx).
    const uint256 pendingTxid = uint256S("0000000000000000000000000000000000000000000000000000000000000001");
    PendingAdd(pendingTxid, sender, MSC_TYPE_SEND_NONFUNGIBLE, propertyId, 1);
    BOOST_CHECK_EQUAL(GetTokenBalance(sender, propertyId, BALANCE), 1);
    BOOST_CHECK_EQUAL(GetAvailableTokenBalance(sender, propertyId), 0);

    // A different confirmed tx spending NFT #1 must validate against confirmed BALANCE, not PENDING.
    const uint256 confirmedTxid = uint256S("0000000000000000000000000000000000000000000000000000000000000002");
    std::vector<unsigned char> payload = CreatePayload_SendNonFungible(propertyId, 1, 1);
    CMPTransaction mpTx;
    mpTx.Set(sender, receiver, 0, confirmedTxid, blockHeight, 0, payload.data(), payload.size(), 0, 0);
    mpTx.unlockLogic();
    BOOST_CHECK_EQUAL(mpTx.interpretPacket(), 0);

    // Teardown
    PendingDelete(pendingTxid);
    update_tally_map(sender, propertyId, -GetTokenBalance(sender, propertyId, BALANCE), BALANCE);
    update_tally_map(receiver, propertyId, -GetTokenBalance(receiver, propertyId, BALANCE), BALANCE);
    MutableConsensusParams().MSC_NONFUNGIBLE_BLOCK = oldNftBlock;
    delete pDbNFT;
    pDbNFT = oldNftDb;
    delete pDbSpInfo;
    pDbSpInfo = oldSpInfo;
    if (createdVi) {
        omniValidationInterface.reset();
    }
}

BOOST_AUTO_TEST_SUITE_END()
