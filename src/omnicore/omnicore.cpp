/**
 * @file omnicore.cpp
 *
 * This file contains the core of Omni Core.
 */

#include <atomic>
#include <cstdint>
#include <memory>
#include <omnicore/omnicore.h>

#include <omnicore/activation.h>
#include <omnicore/coinscache.h>
#include <omnicore/consensushash.h>
#include <omnicore/convert.h>
#include <omnicore/dbaddress.h>
#include <omnicore/dbbase.h>
#include <omnicore/dbfees.h>
#include <omnicore/dbspinfo.h>
#include <omnicore/dbstolist.h>
#include <omnicore/dbtradelist.h>
#include <omnicore/dbtransaction.h>
#include <omnicore/dbtxlist.h>
#include <omnicore/dex.h>
#include <omnicore/errors.h>
#include <omnicore/log.h>
#include <omnicore/mdex.h>
#include <omnicore/mempool.h>
#include <omnicore/notifications.h>
#include <omnicore/parsing.h>
#include <omnicore/pending.h>
#include <omnicore/persistence.h>
#include <omnicore/rules.h>
#include <omnicore/script.h>
#include <omnicore/seedblocks.h>
#include <omnicore/sp.h>
#include <omnicore/tally.h>
#include <omnicore/tx.h>
#include <omnicore/utilsbitcoin.h>
#include <omnicore/utilsui.h>
#include <omnicore/version.h>
#include <omnicore/walletutils.h>

#include <base58.h>
#include <chain.h>
#include <chainparams.h>
#include <coins.h>
#include <core_io.h>
#include <fs.h>
#include <key_io.h>
#include <init.h>
#include <validation.h>
#include <primitives/block.h>
#include <primitives/transaction.h>
#include <script/script.h>
#include <script/standard.h>
#include <shutdown.h>
#include <sync.h>
#include <tinyformat.h>
#include <txmempool.h>
#include <uint256.h>
#include <undo.h>
#include <node/blockstorage.h>
#include <node/context.h>
#include <node/interface_ui.h>
#include <util/system.h>
#include <util/strencodings.h>
#include <util/time.h>
#include <util/translation.h>
#include <validationinterface.h>
#ifdef ENABLE_WALLET
#include <wallet/ismine.h>
#include <wallet/wallet.h>
#endif

#include <assert.h>
#include <stdint.h>
#include <stdio.h>

#include <set>
#include <string>
#include <unordered_map>
#include <vector>

using namespace mastercore;

bool fAddressIndex = false;

//! Global lock for state objects
RecursiveMutex cs_tally;

//! Fee rate for Omni reference outputs (dust). Follows -minrelaytxfee (see node/mempool_args.cpp),
//! like the global minRelayTxFee did before the Bitcoin Core 24 rebase. Do not use DUST_RELAY_TX_FEE here:
//! OmniGetDustThreshold() already multiplies by 3, which would make reference outputs 3x too large.
CFeeRate minRelayTxFee{DEFAULT_MIN_RELAY_TX_FEE};

//! Exodus address (changes based on network)
static std::string exodus_address = "1EXoDusjGwvnjZUyKkxZ4UHEf77z6A5S4P";

//! Mainnet Exodus address
static const std::string exodus_mainnet = "1EXoDusjGwvnjZUyKkxZ4UHEf77z6A5S4P";
//! Testnet Exodus address
static const std::string exodus_testnet = "mpexoDuSkGGqvqrkrjiFng38QPkJQVFyqv";
//! Testnet Exodus crowdsale address
static const std::string getmoney_testnet = "moneyqMan7uh8FqdCA2BV5yZ8qVrc9ikLP";

//! Unix time at end of Exodus crowdsale
static const int64_t exodus_end_secs = 1377993874;

//! Total amount of Dev OMNI (Dev MSC) to be issued
static const int64_t all_reward = 5631623576222;

//! Seconds per year used for Dev OMNI calculations
static const double seconds_in_one_year = 31556926;

/**
 * Used to indicate, whether to automatically commit created transactions.
 *
 * Can be set with configuration "-autocommit" or RPC "setautocommit_OMNI".
 */
bool autoCommit = true;

//! Number of "Dev Omni" of the last processed block
std::atomic<int64_t> exodus_prev = 0;

//! Path for file based persistence
fs::path pathStateFiles;

//! LevelDB based storage for currencies, smart properties and tokens
CMPSPInfo* mastercore::pDbSpInfo;
//! LevelDB based storage for transactions, with txid as key and validity bit, and other data as value
CMPTxList* mastercore::pDbTransactionList;
//! LevelDB based storage for the MetaDEx trade history
CMPTradeList* mastercore::pDbTradeList;
//! LevelDB based storage for STO recipients
CMPSTOList* mastercore::pDbStoList;
//! LevelDB based storage for storing Omni transaction validation and position in block data
COmniTransactionDB* mastercore::pDbTransaction;
//! LevelDB based storage for the MetaDEx fee cache
COmniFeeCache* mastercore::pDbFeeCache;
//! LevelDB based storage for the MetaDEx fee distributions
COmniFeeHistory* mastercore::pDbFeeHistory;
//! LevelDB based storage for UITs
CMPNonFungibleTokensDB* mastercore::pDbNFT;
//! LevelDB based storage fo experimental btc addresses
COmniAddressDB* mastercore::pDbAddress;
//! LevelDB snapshot based storage for coins cache
COmniCoinsCache* mastercore::pCoinsCache;

//! Undo data for the confirmed block Omni is currently parsing. Spent inputs
//! of that block are resolved from this undo record when the live coins
//! sources miss, so catch-up does not depend on -txindex or on whether the
//! tip UTXO set still contains the prevout.
struct ConfirmedBlockUndoCache {
    const CBlockIndex* pindex{nullptr};
    const CTransaction* tx_for_lookup{nullptr};
    unsigned int idx_for_lookup{0};
    bool idx_verified{false};
    bool idx_lookup_attempted{false};
    CBlockUndo undo;
    bool loaded{false};
    bool available{false};
};
static thread_local ConfirmedBlockUndoCache g_confirmed_block_undo;

//! Sticky fail-closed flag: a confirmed Omni input could not be resolved.
//! Block processing must not advance Omni state after this is set.
static std::atomic_bool g_omni_confirmed_input_lookup_failed{false};

//! True from the start of a confirmed block's Omni processing until
//! EndProcessTx finishes. A half-parsed block must not be persisted.
static std::atomic_bool g_omni_state_incomplete{false};

//! Last block whose Omni processing completed. Shutdown persists this
//! block, not a Bitcoin tip that catch-up has not finished parsing.
static std::atomic<const CBlockIndex*> g_omni_last_fully_parsed{nullptr};

bool OmniConfirmedInputLookupFailed()
{
    return g_omni_confirmed_input_lookup_failed.load(std::memory_order_acquire);
}

bool OmniStateIncomplete()
{
    return g_omni_state_incomplete.load(std::memory_order_acquire) || OmniConfirmedInputLookupFailed();
}

void MarkOmniBlockParseStarted()
{
    g_omni_state_incomplete.store(true, std::memory_order_release);
}

void MarkOmniBlockParseFinished(const CBlockIndex* pindex)
{
    g_omni_last_fully_parsed.store(pindex, std::memory_order_release);
    g_omni_state_incomplete.store(false, std::memory_order_release);
}

const CBlockIndex* OmniLastFullyParsedBlock()
{
    return g_omni_last_fully_parsed.load(std::memory_order_acquire);
}

void SetOmniLastFullyParsedBlock(const CBlockIndex* pindex)
{
    g_omni_last_fully_parsed.store(pindex, std::memory_order_release);
}

void ResetOmniParseState()
{
    g_omni_confirmed_input_lookup_failed.store(false, std::memory_order_release);
    g_omni_state_incomplete.store(false, std::memory_order_release);
    g_omni_last_fully_parsed.store(nullptr, std::memory_order_release);
}

static void InvalidateOmniPersist()
{
    try {
        fs::path persistPath = gArgs.GetDataDirNet() / "MP_persist";
        if (fs::exists(persistPath)) {
            fs::remove_all(persistPath);
        }
    } catch (const fs::filesystem_error& e) {
        PrintToLog("Failed to delete Omni persistence after incomplete block parse: %s\n", e.what());
    }
}

/**
 * A confirmed Omni input could not be resolved. Invalidate persisted state
 * and shut down even if -overrideforcedshutdown is set: that flag must not
 * keep a node running on a skipped confirmed transaction.
 */
static void HaltOnUnresolvedConfirmedInput(const std::string& msg)
{
    PrintToLog("%s\n", msg);
    g_omni_confirmed_input_lookup_failed.store(true, std::memory_order_release);
    g_omni_state_incomplete.store(true, std::memory_order_release);
    InvalidateOmniPersist();
    AbortNode(msg);
}

void HaltOmniOnProcessingGap(const std::string& msg)
{
    PrintToLog("%s\n", msg);
    MarkOmniBlockParseStarted();
    InvalidateOmniPersist();
    AbortNode(msg);
}

/**
 * Bind the confirmed transaction GetCoin should use for undo lookup, and
 * restore the previous binding on scope exit. Nested ParseTransaction calls
 * must not wipe an outer block parse, and a returned ProcessTransaction
 * must not leave a dangling pointer.
 */
class ConfirmedTxLookupScope
{
    const CTransaction* prev_tx{nullptr};
    unsigned int prev_idx{0};
    bool prev_idx_verified{false};
    bool prev_idx_lookup_attempted{false};
    ConfirmedBlockUndoCache saved_cache;
    bool bound{false};
    bool replaced_block{false};

public:
    ConfirmedTxLookupScope() = default;

    void Bind(const CBlockIndex* pindex, const CTransaction& tx, unsigned int idx, bool idx_verified = true)
    {
        if (pindex == nullptr) {
            return;
        }
        prev_tx = g_confirmed_block_undo.tx_for_lookup;
        prev_idx = g_confirmed_block_undo.idx_for_lookup;
        prev_idx_verified = g_confirmed_block_undo.idx_verified;
        prev_idx_lookup_attempted = g_confirmed_block_undo.idx_lookup_attempted;
        bound = true;
        if (g_confirmed_block_undo.pindex != pindex) {
            saved_cache = std::move(g_confirmed_block_undo);
            replaced_block = true;
            BeginConfirmedBlockParse(pindex);
        }
        g_confirmed_block_undo.tx_for_lookup = &tx;
        g_confirmed_block_undo.idx_for_lookup = idx;
        g_confirmed_block_undo.idx_verified = idx_verified;
        g_confirmed_block_undo.idx_lookup_attempted = idx_verified;
    }

    /** Hide any outer confirmed-tx binding for an unmatched read-only parse. */
    void Unbind()
    {
        if (!bound) {
            prev_tx = g_confirmed_block_undo.tx_for_lookup;
            prev_idx = g_confirmed_block_undo.idx_for_lookup;
            prev_idx_verified = g_confirmed_block_undo.idx_verified;
            prev_idx_lookup_attempted = g_confirmed_block_undo.idx_lookup_attempted;
            bound = true;
        }
        g_confirmed_block_undo.tx_for_lookup = nullptr;
        g_confirmed_block_undo.idx_for_lookup = 0;
        g_confirmed_block_undo.idx_verified = false;
        g_confirmed_block_undo.idx_lookup_attempted = false;
    }

    ~ConfirmedTxLookupScope()
    {
        if (!bound) {
            return;
        }
        if (replaced_block) {
            g_confirmed_block_undo = std::move(saved_cache);
        } else {
            g_confirmed_block_undo.tx_for_lookup = prev_tx;
            g_confirmed_block_undo.idx_for_lookup = prev_idx;
            g_confirmed_block_undo.idx_verified = prev_idx_verified;
            g_confirmed_block_undo.idx_lookup_attempted = prev_idx_lookup_attempted;
        }
    }
};

static bool LoadConfirmedBlockUndo(const CBlockIndex* pindex)
{
    if (pindex == nullptr || pindex->nHeight <= 0) {
        return false;
    }
    if (g_confirmed_block_undo.loaded && g_confirmed_block_undo.pindex == pindex) {
        return g_confirmed_block_undo.available;
    }
    g_confirmed_block_undo.pindex = pindex;
    g_confirmed_block_undo.undo.vtxundo.clear();
    g_confirmed_block_undo.available = node::UndoReadFromDisk(g_confirmed_block_undo.undo, pindex);
    g_confirmed_block_undo.loaded = true;
    return g_confirmed_block_undo.available;
}

void BeginConfirmedBlockParse(const CBlockIndex* pindex)
{
    // Bind the block now and load undo data only if a later GetCoin miss
    // needs it. Most blocks never take that path.
    g_confirmed_block_undo = ConfirmedBlockUndoCache{};
    g_confirmed_block_undo.pindex = pindex;
}

void EndConfirmedBlockParse()
{
    g_confirmed_block_undo = ConfirmedBlockUndoCache{};
}

/**
 * Resolve a spent input from the undo data of the confirmed block currently
 * being parsed. The returned script, value, and height are the chain undo
 * record written when Bitcoin connected the block.
 */
static bool FindConfirmedTxIndex(const CBlockIndex* pindex, const uint256& txid, unsigned int& idx)
{
    CBlock block;
    if (pindex == nullptr || !node::ReadBlockFromDisk(block, pindex, Params().GetConsensus())) {
        return false;
    }
    for (unsigned int i = 0; i < block.vtx.size(); ++i) {
        if (block.vtx[i]->GetHash() == txid) {
            idx = i;
            return true;
        }
    }
    return false;
}

static bool GetCoinFromConfirmedUndo(const CTransaction& tx, const COutPoint& outpoint, Coin& coin)
{
    if (tx.IsCoinBase() || g_confirmed_block_undo.pindex == nullptr) {
        return false;
    }
    if (!g_confirmed_block_undo.idx_verified) {
        if (g_confirmed_block_undo.idx_lookup_attempted) {
            return false;
        }
        g_confirmed_block_undo.idx_lookup_attempted = true;
        unsigned int resolvedIdx = 0;
        if (!FindConfirmedTxIndex(g_confirmed_block_undo.pindex, tx.GetHash(), resolvedIdx)) {
            return false;
        }
        g_confirmed_block_undo.idx_for_lookup = resolvedIdx;
        g_confirmed_block_undo.idx_verified = true;
    }
    const unsigned int idx = g_confirmed_block_undo.idx_for_lookup;
    if (idx == 0) {
        return false;
    }
    if (!LoadConfirmedBlockUndo(g_confirmed_block_undo.pindex)) {
        return false;
    }
    if (g_confirmed_block_undo.undo.vtxundo.size() + 1 <= idx) {
        return false;
    }
    const CTxUndo& txundo = g_confirmed_block_undo.undo.vtxundo[idx - 1];
    if (txundo.vprevout.size() != tx.vin.size()) {
        return false;
    }
    for (unsigned int i = 0; i < tx.vin.size(); ++i) {
        if (tx.vin[i].prevout == outpoint && !txundo.vprevout[i].IsSpent()) {
            coin = txundo.vprevout[i];
            return true;
        }
    }
    return false;
}

//! In-memory collection of DEx offers
OfferMap mastercore::my_offers;
//! In-memory collection of DEx accepts
AcceptMap mastercore::my_accepts;
//! In-memory collection of active crowdsales
CrowdMap mastercore::my_crowds;

//! Set containing properties that have freezing enabled
std::set<std::pair<uint32_t,int> > setFreezingEnabledProperties;
//! Set containing addresses that have been frozen
std::set<std::pair<std::string,uint32_t> > setFrozenAddresses;

//! In-memory collection of all amounts for all addresses for all properties
std::unordered_map<std::string, CMPTally> mastercore::mp_tally_map;

// Only needed for GUI:

//! Available balances of wallet properties
std::map<uint32_t, int64_t> global_balance_money;
//! Reserved balances of wallet propertiess
std::map<uint32_t, int64_t> global_balance_reserved;
//! Vector containing a list of properties relative to the wallet
std::set<uint32_t> global_wallet_property_list;
//! Set of addresses owned by the wallet
std::set<std::string> wallet_addresses;

extern void DoWarning(const bilingual_str& warning);

bool fOmniSafeAddresses = false;

std::string mastercore::strMPProperty(uint32_t propertyId)
{
    // test user-token
    if (0x80000000 & propertyId) {
        return strprintf("Test token: %d : 0x%08X", 0x7FFFFFFF & propertyId, propertyId);
    } else {
        return getTokenLabel(propertyId);
    }

    return "*unknown*";
}

std::string FormatDivisibleShortMP(int64_t n)
{
    if (n == std::numeric_limits<int64_t>::min()) // Avoids overflow when getting absolute value
        return "ErrorAmount";
    int64_t n_abs = (n > 0 ? n : -n);
    int64_t quotient = n_abs / COIN;
    int64_t remainder = n_abs % COIN;
    std::string str = strprintf("%d.%08d", quotient, remainder);
    // clean up trailing zeros - good for RPC not so much for UI
    str.erase(str.find_last_not_of('0') + 1, std::string::npos);
    if (str.length() > 0) {
        std::string::iterator it = str.end() - 1;
        if (*it == '.') {
            str.erase(it);
        }
    } //get rid of trailing dot if non decimal
    return str;
}

std::string FormatDivisibleMP(int64_t n, bool fSign)
{
    // Note: not using straight sprintf here because we do NOT want
    // localized number formatting.
    if (n == std::numeric_limits<int64_t>::min()) // Avoids overflow when getting absolute value
        return "ErrorAmount";
    int64_t n_abs = (n > 0 ? n : -n);
    int64_t quotient = n_abs / COIN;
    int64_t remainder = n_abs % COIN;
    std::string str = strprintf("%d.%08d", quotient, remainder);

    if (!fSign) return str;

    if (n < 0)
        str.insert((unsigned int) 0, 1, '-');
    else
        str.insert((unsigned int) 0, 1, '+');
    return str;
}

std::string FormatIndivisibleMP(int64_t n)
{
    return strprintf("%d", n);
}

std::string FormatShortMP(uint32_t property, int64_t n)
{
    if (isPropertyDivisible(property)) {
        return FormatDivisibleShortMP(n);
    } else {
        return FormatIndivisibleMP(n);
    }
}

std::string FormatMP(uint32_t property, int64_t n, bool fSign)
{
    if (isPropertyDivisible(property)) {
        return FormatDivisibleMP(n, fSign);
    } else {
        return FormatIndivisibleMP(n);
    }
}

std::string FormatByType(int64_t amount, uint16_t propertyType)
{
    if (propertyType & MSC_PROPERTY_TYPE_INDIVISIBLE) {
        return FormatIndivisibleMP(amount);
    } else {
        return FormatDivisibleMP(amount);
    }
}

CMPTally* mastercore::getTally(const std::string& address)
{
    std::unordered_map<std::string, CMPTally>::iterator it = mp_tally_map.find(address);

    if (it != mp_tally_map.end()) return &(it->second);

    return static_cast<CMPTally*>(nullptr);
}

// look at balance for an address
int64_t GetTokenBalance(const std::string& address, uint32_t propertyId, TallyType ttype)
{
    int64_t balance = 0;
    if (TALLY_TYPE_COUNT <= ttype) {
        return 0;
    }

    LOCK(cs_tally);
    const std::unordered_map<std::string, CMPTally>::iterator my_it = mp_tally_map.find(address);
    if (my_it != mp_tally_map.end()) {
        balance = (my_it->second).getMoney(propertyId, ttype);
    }

    return balance;
}

int64_t GetAvailableTokenBalance(const std::string& address, uint32_t propertyId)
{
    int64_t money = GetTokenBalance(address, propertyId, BALANCE);
    int64_t pending = GetTokenBalance(address, propertyId, PENDING);

    if (0 > pending) {
        return (money + pending); // show the decrease in available money
    }

    return money;
}

int64_t GetReservedTokenBalance(const std::string& address, uint32_t propertyId)
{
    int64_t nReserved = 0;
    nReserved += GetTokenBalance(address, propertyId, ACCEPT_RESERVE);
    nReserved += GetTokenBalance(address, propertyId, METADEX_RESERVE);
    nReserved += GetTokenBalance(address, propertyId, SELLOFFER_RESERVE);

    return nReserved;
}

int64_t GetFrozenTokenBalance(const std::string& address, uint32_t propertyId)
{
    int64_t frozen = 0;

    if (isAddressFrozen(address, propertyId)) {
        frozen = GetTokenBalance(address, propertyId, BALANCE);
    }

    return frozen;
}

bool mastercore::isTestEcosystemProperty(uint32_t propertyId)
{
    if ((OMNI_PROPERTY_TMSC == propertyId) || (TEST_ECO_PROPERTY_1 <= propertyId)) return true;

    return false;
}

bool mastercore::isMainEcosystemProperty(uint32_t propertyId)
{
    if ((OMNI_PROPERTY_BTC != propertyId) && !isTestEcosystemProperty(propertyId)) return true;

    return false;
}

void mastercore::ClearFreezeState()
{
    // Should only ever be called in the event of a reorg
    setFreezingEnabledProperties.clear();
    setFrozenAddresses.clear();
}

void mastercore::PrintFreezeState()
{
    PrintToLog("setFrozenAddresses state:\n");
    for (std::set<std::pair<std::string,uint32_t> >::iterator it = setFrozenAddresses.begin(); it != setFrozenAddresses.end(); it++) {
        PrintToLog("  %s:%d\n", (*it).first, (*it).second);
    }
    PrintToLog("setFreezingEnabledProperties state:\n");
    for (std::set<std::pair<uint32_t,int> >::iterator it = setFreezingEnabledProperties.begin(); it != setFreezingEnabledProperties.end(); it++) {
        PrintToLog("  %d:%d\n", (*it).first, (*it).second);
    }
}

void mastercore::enableFreezing(uint32_t propertyId, int liveBlock)
{
    setFreezingEnabledProperties.insert(std::make_pair(propertyId, liveBlock));
    assert(isFreezingEnabled(propertyId, liveBlock));
    PrintToLog("Freezing for property %d will be enabled at block %d.\n", propertyId, liveBlock);
}

void mastercore::disableFreezing(uint32_t propertyId)
{
    int liveBlock = 0;
    auto it = setFreezingEnabledProperties.lower_bound(std::make_pair(propertyId, 0));
    if (it != setFreezingEnabledProperties.end() && it->first == propertyId) {
        liveBlock = it->second;
        setFreezingEnabledProperties.erase(it);
    }
    assert(liveBlock > 0);
    PrintToLog("Freezing for property %d has been disabled.\n", propertyId);

    // When disabling freezing for a property, all frozen addresses for that property will be unfrozen!
    for (auto it = setFrozenAddresses.begin(); it != setFrozenAddresses.end(); ) {
        if ((*it).second == propertyId) {
            PrintToLog("Address %s has been unfrozen for property %d.\n", (*it).first, propertyId);
            it = setFrozenAddresses.erase(it);
        } else {
            it++;
        }
    }

    assert(!isFreezingEnabled(propertyId, liveBlock));
}

bool mastercore::isFreezingEnabled(uint32_t propertyId, int block)
{
    auto it = setFreezingEnabledProperties.lower_bound(std::make_pair(propertyId, 0));
    return it != setFreezingEnabledProperties.end() && it->first == propertyId && block >= it->second;
}

void mastercore::freezeAddress(const std::string& address, uint32_t propertyId)
{
    setFrozenAddresses.insert(std::make_pair(address, propertyId));
    assert(isAddressFrozen(address, propertyId));
    PrintToLog("Address %s has been frozen for property %d.\n", address, propertyId);
}

void mastercore::unfreezeAddress(const std::string& address, uint32_t propertyId)
{
    setFrozenAddresses.erase(std::make_pair(address, propertyId));
    assert(!isAddressFrozen(address, propertyId));
    PrintToLog("Address %s has been unfrozen for property %d.\n", address, propertyId);
}

bool mastercore::isAddressFrozen(const std::string& address, uint32_t propertyId)
{
    return setFrozenAddresses.count(std::make_pair(address, propertyId));
}

std::string mastercore::getTokenLabel(uint32_t propertyId)
{
    static const auto isMainnet = MainNet();
    switch (propertyId) {
        case OMNI_PROPERTY_BTC: return "BTC";
        case OMNI_PROPERTY_MSC: return "OMN";
        case OMNI_PROPERTY_TMSC: return "TOMN";
        case OMNI_PROPERTY_EMAID: if (isMainnet) return "EMAID"; break;
        case OMNI_PROPERTY_USDT: if (isMainnet) return "USDT"; break;
    }
    return strprintf("SPT#%d", propertyId);
}

// get total tokens for a property
// optionally counts the number of addresses who own that property: n_owners_total
int64_t mastercore::getTotalTokens(uint32_t propertyId, int64_t* n_owners_total)
{
    int64_t prev = 0;
    int64_t owners = 0;
    int64_t totalTokens = 0;

    LOCK(cs_tally);

    CMPSPInfo::Entry property;
    if (false == pDbSpInfo->getSP(propertyId, property)) {
        return 0; // property ID does not exist
    }

    if (!property.fixed || n_owners_total) {
        for (std::unordered_map<std::string, CMPTally>::const_iterator it = mp_tally_map.begin(); it != mp_tally_map.end(); ++it) {
            const CMPTally& tally = it->second;

            totalTokens += tally.getMoney(propertyId, BALANCE);
            totalTokens += tally.getMoney(propertyId, SELLOFFER_RESERVE);
            totalTokens += tally.getMoney(propertyId, ACCEPT_RESERVE);
            totalTokens += tally.getMoney(propertyId, METADEX_RESERVE);

            if (prev != totalTokens) {
                prev = totalTokens;
                owners++;
            }
        }
        int64_t cachedFee = pDbFeeCache->GetCachedAmount(propertyId);
        totalTokens += cachedFee;
    }

    if (property.fixed) {
        totalTokens = property.num_tokens; // only valid for TX50
    }

    if (n_owners_total) *n_owners_total = owners;

    return totalTokens;
}

// return true if everything is ok
bool mastercore::update_tally_map(const std::string& who, uint32_t propertyId, int64_t amount, TallyType ttype)
{
    if (0 == amount) {
        PrintToLog("%s(%s, %u=0x%X, %+d, ttype=%d) ERROR: amount to credit or debit is zero\n", __func__, who, propertyId, propertyId, amount, ttype);
        return false;
    }
    if (ttype >= TALLY_TYPE_COUNT) {
        PrintToLog("%s(%s, %u=0x%X, %+d, ttype=%d) ERROR: invalid tally type\n", __func__, who, propertyId, propertyId, amount, ttype);
        return false;
    }

    bool bRet = false;
    int64_t before = 0;
    int64_t after = 0;

    LOCK(cs_tally);

    if (ttype == BALANCE && amount < 0) {
        assert(!isAddressFrozen(who, propertyId)); // for safety, this should never fail if everything else is working properly.
    }

    before = GetTokenBalance(who, propertyId, ttype);

    std::unordered_map<std::string, CMPTally>::iterator my_it = mp_tally_map.find(who);
    if (my_it == mp_tally_map.end()) {
        // insert an empty element
        my_it = (mp_tally_map.insert(std::make_pair(who, CMPTally()))).first;
        if (fQtMode && IsMyAddressAllWallets(who)) {
            wallet_addresses.insert(who);
        }
    }

    CMPTally& tally = my_it->second;
    bRet = tally.updateMoney(propertyId, amount, ttype);

    after = GetTokenBalance(who, propertyId, ttype);
    if (!bRet) {
        assert(before == after);
        PrintToLog("%s(%s, %u=0x%X, %+d, ttype=%d) ERROR: insufficient balance (=%d)\n", __func__, who, propertyId, propertyId, amount, ttype, before);
    }
    if (msc_debug_tally && (exodus_address != who || msc_debug_exo)) {
        PrintToLog("%s(%s, %u=0x%X, %+d, ttype=%d): before=%d, after=%d\n", __func__, who, propertyId, propertyId, amount, ttype, before, after);
    }

    return bRet;
}

////////////////////////////////////////////////////////////////////////////////////////////////////////
//
// some old TODOs
//  6) verify large-number calculations (especially divisions & multiplications)
//  9) build in consesus checks with the masterchain.info & masterchest.info -- possibly run them automatically, daily (?)
// 10) need a locking mechanism between Core & Qt -- to retrieve the tally, for instance, this and similar to this: LOCK(wallet->cs_wallet);
//

/**
 * Calculates the total number of "development OMNI/mastercoins" that should exist
 * for the passed timestamp. This is a function with no side effects and does
 * not account for the fact that timestamps can sometimes appear out-of-order.
 * Management of previous values and "high-water mark" logic must be provided by the caller.

 * @param nTime  The timestamp of the block to calculate the "Dev OMNI/MSC" for
 * @return The number of "Dev OMNI/MSC" calculated
 */
static int64_t calculate_devmsc(unsigned int nTime)
{
    // taken mainly from msc_validate.py: def get_available_reward(height, c)
    const double seconds_passed = nTime - exodus_end_secs; // exodus bootstrap deadline
    const double years = seconds_passed / seconds_in_one_year;
    const double part_available = 1 - pow(0.5, years);
    const double available_reward = all_reward * part_available;

    return rounduint64(available_reward);
}

/**
 * Calculates and updates the "development OMNI/mastercoins".
 *
 * For every 10 MSC sold during the Exodus period, 1 additional "Dev MSC" was generated,
 * which are being awarded to the Exodus address slowly over the years.
 *
 * @see The "Dev MSC" specification:
 * https://github.com/OmniLayer/spec#development-mastercoins-dev-msc-previously-reward-mastercoins
 *
 * Note:
 * If timestamps are out of order, then previously vested "Dev MSC" are not voided.
 *
 * @param nTime  The timestamp of the block to update the "Dev MSC" for
 * @return The number of "Dev MSC" generated
 */
int64_t calculate_and_update_devmsc(unsigned int nTime, int block)
{
    // Allow disable of Dev MSC for fee cache test on regtest only
    if (Params().NetworkIDString() == CBaseChainParams::REGTEST && gArgs.GetBoolArg("-disabledevmsc", false)) {
        return 0;
    }

    // do nothing if before end of fundraiser
    if (nTime < exodus_end_secs) return 0;

    // Calculate total devmsc for nTime and delta from previous block
    int64_t devmsc = calculate_devmsc(nTime);
    int64_t exodus_delta = devmsc - exodus_prev;

    if (msc_debug_exo) PrintToLog("devmsc=%d, exodus_prev=%d, exodus_delta=%d\n", devmsc, exodus_prev, exodus_delta);

    // skip if a block's timestamp is older than that of a previous one!
    if (0 > exodus_delta) return 0;

    // sanity check that devmsc isn't an impossible value
    if (devmsc > all_reward || 0 > devmsc) {
        PrintToLog("%s(): ERROR: insane number of Dev OMNI (nTime=%d, exodus_prev=%d, devmsc=%d)\n", __func__, nTime, exodus_prev, devmsc);
        return 0;
    }

    if (exodus_delta > 0) {
        update_tally_map(exodus_address, OMNI_PROPERTY_MSC, exodus_delta, BALANCE);
        exodus_prev = devmsc;
    }

    NotifyTotalTokensChanged(OMNI_PROPERTY_MSC, block);

    return exodus_delta;
}

uint32_t mastercore::GetNextPropertyId(bool maineco)
{
    if (!pDbSpInfo)
        return 0;

    if (maineco) {
        return pDbSpInfo->peekNextSPID(1);
    } else {
        return pDbSpInfo->peekNextSPID(2);
    }
}

// Perform any actions that need to be taken when the total number of tokens for a property ID changes
void NotifyTotalTokensChanged(uint32_t propertyId, int block)
{
    pDbFeeCache->UpdateDistributionThresholds(propertyId);
    if (IsFeatureActivated(FEATURE_FEES, block)) {
        pDbFeeCache->EvalCache(propertyId, block);
    }
}

void CheckWalletUpdate()
{
    // because the wallet balance cache is *only* used by the UI, it's not needed,
    // when the daemon is running without UI.
    if (!fQtMode) {
        return;
    }

#ifdef ENABLE_WALLET
    LOCK(cs_tally);

    auto update_tally = [](const std::string& address, CMPTally& tally) {
        // iterate only those properties in the TokenMap for this address
        tally.init();
        uint32_t propertyId;
        while (0 != (propertyId = tally.next())) {
            // add to the global wallet property list
            global_wallet_property_list.insert(propertyId);
            // work out the balances and add to globals
            global_balance_money[propertyId] += GetAvailableTokenBalance(address, propertyId);
            global_balance_reserved[propertyId] += GetTokenBalance(address, propertyId, SELLOFFER_RESERVE);
            global_balance_reserved[propertyId] += GetTokenBalance(address, propertyId, METADEX_RESERVE);
            global_balance_reserved[propertyId] += GetTokenBalance(address, propertyId, ACCEPT_RESERVE);
        }
    };

    // balance changes were found in the wallet, update the global totals and signal a Omni balance change
    global_balance_money.clear();
    global_balance_reserved.clear();

    if (global_wallet_property_list.empty()) {
        wallet_addresses.clear();
        // populate global balance totals and wallet property list - note global balances do not include additional balances from watch-only addresses
        for (std::unordered_map<std::string, CMPTally>::iterator my_it = mp_tally_map.begin(); my_it != mp_tally_map.end(); ++my_it) {
            if (!IsMyAddressAllWallets(my_it->first)) continue;
            wallet_addresses.insert(my_it->first);
            update_tally(my_it->first, my_it->second);
        }
    } else {
        for (auto& address : wallet_addresses) {
            auto it = mp_tally_map.find(address);
            if (it != mp_tally_map.end()) {
                update_tally(it->first, it->second);
            }
        }
    }
    // signal an Omni balance change
    uiInterface.OmniBalanceChanged();
#endif
}

/**
 * Executes Exodus crowdsale purchases.
 *
 * @return True, if it was a valid purchase
 */
static bool TXExodusFundraiser(const CTransaction& tx, const std::string& sender, int64_t amountInvested, int nBlock, unsigned int nTime)
{
    const int secondsPerWeek = 60 * 60 * 24 * 7;
    const CConsensusParams& params = ConsensusParams();

    if (nBlock >= params.GENESIS_BLOCK && nBlock <= params.LAST_EXODUS_BLOCK) {
        int deadlineTimeleft = params.exodusDeadline - nTime;
        double bonusPercentage = params.exodusBonusPerWeek * deadlineTimeleft / secondsPerWeek;
        double bonus = 1.0 + std::max(bonusPercentage, 0.0);

        int64_t amountGenerated = round(params.exodusReward * amountInvested * bonus);
        if (amountGenerated > 0) {
            PrintToLog("Exodus Fundraiser tx detected, tx %s generated %s\n", tx.GetHash().ToString(), FormatDivisibleMP(amountGenerated));

            assert(update_tally_map(sender, OMNI_PROPERTY_MSC, amountGenerated, BALANCE));
            assert(update_tally_map(sender, OMNI_PROPERTY_TMSC, amountGenerated, BALANCE));

            return true;
        }
    }

    return false;
}

//! Cache for potential Omni Layer transactions
static std::set<uint256> setMarkerCache;

//! Guards marker cache
static RecursiveMutex cs_marker_cache;

/**
 * Returns the encoding class, used to embed a payload.
 *
 *   0 None
 *   1 Class A (p2pkh)
 *   2 Class B (multisig)
 *   3 Class C (op-return)
 */
int mastercore::GetEncodingClass(const CTransaction& tx, int nBlock)
{
    bool hasExodus = false;
    bool hasMultisig = false;
    bool hasOpReturn = false;
    bool hasMoney = false;

    /* Fast Search
     * Perform a string comparison on hex for each scriptPubKey & look directly for Exodus hash160 bytes or omni marker bytes
     * This allows to drop non-Omni transactions with less work
     */
    constexpr const char* strClassC = "6f6d6e69";
    constexpr const char* strClassAB = "76a914946cb2e08075bcbaf157e47bcb67eb2b2339d24288ac";
    bool examineClosely = false;
    for (unsigned int n = 0; n < tx.vout.size(); ++n) {
        const CTxOut& output = tx.vout[n];
        std::string strSPB = HexStr(output.scriptPubKey.begin(), output.scriptPubKey.end());
        if (strSPB != strClassAB) { // not an exodus marker
            if (nBlock < 395000) { // class C not enabled yet, no need to search for marker bytes
                continue;
            } else {
                if (strSPB.find(strClassC) != std::string::npos) {
                    examineClosely = true;
                    break;
                }
            }
        } else {
            examineClosely = true;
            break;
        }
    }

    // Examine everything when not on mainnet
    if (isNonMainNet()) {
        examineClosely = true;
    }

    if (!examineClosely) return NO_MARKER;

    for (unsigned int n = 0; n < tx.vout.size(); ++n) {
        const CTxOut& output = tx.vout[n];

        TxoutType outType;
        if (!GetOutputType(output.scriptPubKey, outType)) {
            continue;
        }
        if (!IsAllowedOutputType(outType, nBlock)) {
            continue;
        }

        if (outType == TxoutType::PUBKEYHASH) {
            CTxDestination dest;
            if (ExtractDestination(output.scriptPubKey, dest)) {
                if (dest == ExodusAddress()) {
                    hasExodus = true;
                }
                if (dest == ExodusCrowdsaleAddress(nBlock)) {
                    hasMoney = true;
                }
            }
        }
        if (outType == TxoutType::MULTISIG) {
            hasMultisig = true;
        }
        if (outType == TxoutType::NULL_DATA) {
            // Ensure there is a payload, and the first pushed element equals,
            // or starts with the "omni" marker
            std::vector<std::string> scriptPushes;
            if (!GetScriptPushes(output.scriptPubKey, scriptPushes)) {
                continue;
            }
            if (!scriptPushes.empty()) {
                std::vector<unsigned char> vchMarker = GetOmMarker();
                std::vector<unsigned char> vchPushed = ParseHex(scriptPushes[0]);
                if (vchPushed.size() < vchMarker.size()) {
                    continue;
                }
                if (std::equal(vchMarker.begin(), vchMarker.end(), vchPushed.begin())) {
                    hasOpReturn = true;
                }
            }
        }
    }

    if (hasOpReturn) {
        return OMNI_CLASS_C;
    }
    if (hasExodus && hasMultisig) {
        return OMNI_CLASS_B;
    }
    if (hasExodus || hasMoney) {
        return OMNI_CLASS_A;
    }

    return NO_MARKER;
}

/**
 * Fetches transaction inputs and adds them to the coins view cache.
 *
 * @param tx[in]  The transaction to fetch inputs for
 * @return True, if all inputs were successfully added to the cache
 */
bool FillTxInputCache(const CTransaction& tx, CCoinsViewCache& view)
{
    for (auto& txIn : tx.vin) {
        const Coin& coin = view.AccessCoin(txIn.prevout);

        if (!coin.IsSpent()) {
            continue;
        }

        Coin newcoin;
        if (!GetCoin(txIn.prevout, newcoin)) {
            return false;
        }

        view.AddCoin(txIn.prevout, std::move(newcoin), true);
    }

    return true;
}

// idx is position within the block, 0-based
// int msc_tx_push(const CTransaction &wtx, int nBlock, unsigned int idx)
// INPUT: bRPConly -- set to true to avoid moving funds; to be called from various RPC calls like this
// RETURNS: 0 if parsed a MP TX
// RETURNS: < 0 if a non-MP-TX or invalid
// RETURNS: >0 if 1 or more payments have been made
static int parseTransaction(bool bRPConly, CCoinsViewCache& view, const CTransaction& wtx, int nBlock, unsigned int idx, CMPTransaction& mp_tx, unsigned int nTime)
{
    assert(bRPConly == mp_tx.isRpcOnly());

    // A coinbase has no sender input. A marker in its outputs does not make
    // it an Omni transaction. Historically parseTransaction returned -101
    // after the null prevout failed lookup, and the caller skipped it.
    if (wtx.IsCoinBase()) {
        return -1;
    }

    // ### CLASS IDENTIFICATION AND MARKER CHECK ###
    int omniClass = GetEncodingClass(wtx, nBlock);
    if (omniClass == NO_MARKER) {
        return -1; // No Exodus/Omni marker, thus not a valid Omni transaction
    }

    mp_tx.Set(wtx.GetHash(), nBlock, idx, nTime);

    if (!bRPConly || msc_debug_parser_readonly) {
        PrintToLog("____________________________________________________________________________________________________________________________________\n");
        PrintToLog("%s(block=%d, %s idx= %d); txid: %s\n", __func__, nBlock, FormatISO8601DateTime(nTime), idx, wtx.GetHash().GetHex());
    }

    // ### SENDER IDENTIFICATION ###
    std::string strSender;
    int64_t inAll = 0;

    bool forceOverride = true;
    bool isCoinbase = wtx.IsCoinBase();
    const uint256& txid = wtx.GetHash();
    for (size_t i = 0; i < wtx.vout.size(); ++i)
        view.AddCoin(COutPoint(txid, i), Coin(wtx.vout[i], nBlock, isCoinbase), forceOverride);

    // Add previous transaction inputs to the cache
    if (!FillTxInputCache(wtx, view)) {
        PrintToLog("%s() ERROR: failed to get inputs for %s\n", __func__, wtx.GetHash().GetHex());
        return -101;
    }

    assert(view.HaveInputs(wtx));

    if (omniClass != OMNI_CLASS_C)
    {
        // OLD LOGIC - collect input amounts and identify sender via "largest input by sum"
        std::map<std::string, int64_t> inputs_sum_of_values;

        for (unsigned int i = 0; i < wtx.vin.size(); ++i) {
            if (msc_debug_vin) PrintToLog("vin=%d:%s\n", i, ScriptToAsmStr(wtx.vin[i].scriptSig));

            const CTxIn& txIn = wtx.vin[i];
            const Coin& coin = view.AccessCoin(txIn.prevout);
            const CTxOut& txOut = coin.out;

            assert(!txOut.IsNull());

            CTxDestination source;
            TxoutType whichType;
            if (!GetOutputType(txOut.scriptPubKey, whichType)) {
                return -104;
            }
            if (!IsAllowedInputType(whichType, nBlock)) {
                return -105;
            }
            if (ExtractDestination(txOut.scriptPubKey, source)) { // extract the destination of the previous transaction's vout[n] and check it's allowed type
                inputs_sum_of_values[EncodeDestination(source)] += txOut.nValue;
            }
            else return -106;
        }

        int64_t nMax = 0;
        for (std::map<std::string, int64_t>::iterator it = inputs_sum_of_values.begin(); it != inputs_sum_of_values.end(); ++it) { // find largest by sum
            int64_t nTemp = it->second;
            if (nTemp > nMax) {
                strSender = it->first;
                if (msc_debug_exo) PrintToLog("looking for The Sender: %s , nMax=%lu, nTemp=%d\n", strSender, nMax, nTemp);
                nMax = nTemp;
            }
        }
    }
    else
    {
        // NEW LOGIC - the sender is chosen based on the first vin

        // determine the sender, but invalidate transaction, if the input is not accepted
        {
            unsigned int vin_n = 0; // the first input
            if (msc_debug_vin) PrintToLog("vin=%d:%s\n", vin_n, ScriptToAsmStr(wtx.vin[vin_n].scriptSig));

            const CTxIn& txIn = wtx.vin[vin_n];
            const Coin& coin = view.AccessCoin(txIn.prevout);
            const CTxOut& txOut = coin.out;

            assert(!txOut.IsNull());

            TxoutType whichType;
            if (!GetOutputType(txOut.scriptPubKey, whichType)) {
                return -108;
            }
            if (!IsAllowedInputType(whichType, nBlock)) {
                return -109;
            }
            CTxDestination source;
            if (ExtractDestination(txOut.scriptPubKey, source)) {
                strSender = EncodeDestination(source);
            }
            else return -110;
        }
    }

    inAll = view.GetValueIn(wtx);

    int64_t outAll = wtx.GetValueOut();
    int64_t txFee = inAll - outAll; // miner fee

    if (!strSender.empty()) {
        if (msc_debug_verbose) PrintToLog("The Sender: %s : fee= %s\n", strSender, FormatDivisibleMP(txFee));
    } else {
        PrintToLog("The sender is still EMPTY !!! txid: %s\n", wtx.GetHash().GetHex());
        return -5;
    }

    // ### DATA POPULATION ### - save output addresses, values and scripts
    std::string strReference;
    unsigned char single_pkt[MAX_PACKETS * PACKET_SIZE];
    unsigned int packet_size = 0;
    std::vector<std::string> script_data;
    std::vector<std::string> address_data;
    std::vector<int64_t> value_data;

    for (size_t n = 0; n < wtx.vout.size(); ++n) {
        TxoutType whichType;
        if (!GetOutputType(wtx.vout[n].scriptPubKey, whichType)) {
            continue;
        }
        if (!IsAllowedOutputType(whichType, nBlock)) {
            continue;
        }
        CTxDestination dest;
        if (ExtractDestination(wtx.vout[n].scriptPubKey, dest)) {
            if (!(dest == ExodusAddress())) {
                // saving for Class A processing or reference
                GetScriptPushes(wtx.vout[n].scriptPubKey, script_data);
                std::string address = EncodeDestination(dest);
                address_data.push_back(address);
                mp_tx.addValidStmAddress(n, address);
                value_data.push_back(wtx.vout[n].nValue);
                if (msc_debug_parser_data) PrintToLog("saving address_data #%d: %s:%s\n", n, EncodeDestination(dest), ScriptToAsmStr(wtx.vout[n].scriptPubKey));
            }
        }
    }
    if (msc_debug_parser_data) PrintToLog(" address_data.size=%lu\n script_data.size=%lu\n value_data.size=%lu\n", address_data.size(), script_data.size(), value_data.size());

    // ### CLASS A PARSING ###
    if (omniClass == OMNI_CLASS_A) {
        std::string strScriptData;
        std::string strDataAddress;
        std::string strRefAddress;
        unsigned char dataAddressSeq = 0xFF;
        unsigned char seq = 0xFF;
        int64_t dataAddressValue = 0;
        for (unsigned k = 0; k < script_data.size(); ++k) { // Step 1, locate the data packet
            std::string strSub = script_data[k].substr(2,16); // retrieve bytes 1-9 of packet for peek & decode comparison
            seq = (ParseHex(script_data[k].substr(0,2)))[0]; // retrieve sequence number
            if ("0000000000000001" == strSub || "0000000000000002" == strSub) { // peek & decode comparison
                if (strScriptData.empty()) { // confirm we have not already located a data address
                    strScriptData = script_data[k].substr(2*1,2*PACKET_SIZE_CLASS_A); // populate data packet
                    strDataAddress = address_data[k]; // record data address
                    dataAddressSeq = seq; // record data address seq num for reference matching
                    dataAddressValue = value_data[k]; // record data address amount for reference matching
                    if (msc_debug_parser_data) PrintToLog("Data Address located - data[%d]:%s: %s (%s)\n", k, script_data[k], address_data[k], FormatDivisibleMP(value_data[k]));
                } else { // invalidate - Class A cannot be more than one data packet - possible collision, treat as default (BTC payment)
                    strDataAddress.clear(); //empty strScriptData to block further parsing
                    if (msc_debug_parser_data) PrintToLog("Multiple Data Addresses found (collision?) Class A invalidated, defaulting to BTC payment\n");
                    break;
                }
            }
        }
        if (!strDataAddress.empty()) { // Step 2, try to locate address with seqnum = DataAddressSeq+1 (also verify Step 1, we should now have a valid data packet)
            unsigned char expectedRefAddressSeq = dataAddressSeq + 1;
            for (unsigned k = 0; k < script_data.size(); ++k) { // loop through outputs
                seq = (ParseHex(script_data[k].substr(0,2)))[0]; // retrieve sequence number
                if ((address_data[k] != strDataAddress) && (address_data[k] != exodus_address) && (expectedRefAddressSeq == seq)) { // found reference address with matching sequence number
                    if (strRefAddress.empty()) { // confirm we have not already located a reference address
                        strRefAddress = address_data[k]; // set ref address
                        if (msc_debug_parser_data) PrintToLog("Reference Address located via seqnum - data[%d]:%s: %s (%s)\n", k, script_data[k], address_data[k], FormatDivisibleMP(value_data[k]));
                    } else { // can't trust sequence numbers to provide reference address, there is a collision with >1 address with expected seqnum
                        strRefAddress.clear(); // blank ref address
                        if (msc_debug_parser_data) PrintToLog("Reference Address sequence number collision, will fall back to evaluating matching output amounts\n");
                        break;
                    }
                }
            }
            std::vector<int64_t> ExodusValues;
            for (unsigned int n = 0; n < wtx.vout.size(); ++n) {
                CTxDestination dest;
                if (ExtractDestination(wtx.vout[n].scriptPubKey, dest)) {
                    if (dest == ExodusAddress()) {
                        ExodusValues.push_back(wtx.vout[n].nValue);
                    }
                }
            }
            if (strRefAddress.empty()) { // Step 3, if we still don't have a reference address, see if we can locate an address with matching output amounts
                for (unsigned k = 0; k < script_data.size(); ++k) { // loop through outputs
                    if ((address_data[k] != strDataAddress) && (address_data[k] != exodus_address) && (dataAddressValue == value_data[k])) { // this output matches data output, check if matches exodus output
                        for (unsigned int exodus_idx = 0; exodus_idx < ExodusValues.size(); exodus_idx++) {
                            if (value_data[k] == ExodusValues[exodus_idx]) { //this output matches data address value and exodus address value, choose as ref
                                if (strRefAddress.empty()) {
                                    strRefAddress = address_data[k];
                                    if (msc_debug_parser_data) PrintToLog("Reference Address located via matching amounts - data[%d]:%s: %s (%s)\n", k, script_data[k], address_data[k], FormatDivisibleMP(value_data[k]));
                                } else {
                                    strRefAddress.clear();
                                    if (msc_debug_parser_data) PrintToLog("Reference Address collision, multiple potential candidates. Class A invalidated, defaulting to BTC payment\n");
                                    break;
                                }
                            }
                        }
                    }
                }
            }
        } // end if (!strDataAddress.empty())
        if (!strRefAddress.empty()) {
            strReference = strRefAddress; // populate expected var strReference with chosen address (if not empty)
        }
        if (strRefAddress.empty()) {
            strDataAddress.clear(); // last validation step, if strRefAddress is empty, blank strDataAddress so we default to BTC payment
        }
        if (!strDataAddress.empty()) { // valid Class A packet almost ready
            if (msc_debug_parser_data) PrintToLog("valid Class A:from=%s:to=%s:data=%s\n", strSender, strReference, strScriptData);
            packet_size = PACKET_SIZE_CLASS_A;
            memcpy(single_pkt, &ParseHex(strScriptData)[0], packet_size);
        } else {
            // Mostly hit by Exodus fundraiser purchases, so only log it with the parser_data category (#272)
            if ((!bRPConly || msc_debug_parser_readonly) && msc_debug_parser_data) {
                PrintToLog("!! sender: %s , receiver: %s\n", strSender, strReference);
                PrintToLog("!! this may be the BTC payment for an offer !!\n");
            }
        }
    }
    // ### CLASS B / CLASS C PARSING ###
    if ((omniClass == OMNI_CLASS_B) || (omniClass == OMNI_CLASS_C)) {
        if (msc_debug_parser_data) PrintToLog("Beginning reference identification\n");
        bool referenceFound = false; // bool to hold whether we've found the reference yet
        bool changeRemoved = false; // bool to hold whether we've ignored the first output to sender as change
        unsigned int potentialReferenceOutputs = 0; // int to hold number of potential reference outputs
        for (unsigned k = 0; k < address_data.size(); ++k) { // how many potential reference outputs do we have, if just one select it right here
            const std::string& addr = address_data[k];
            if (msc_debug_parser_data) PrintToLog("ref? data[%d]:%s: %s (%s)\n", k, script_data[k], addr, FormatIndivisibleMP(value_data[k]));
            if (addr != exodus_address) {
                ++potentialReferenceOutputs;
                if (1 == potentialReferenceOutputs) {
                    strReference = addr;
                    referenceFound = true;
                    if (msc_debug_parser_data) PrintToLog("Single reference potentially id'd as follows: %s \n", strReference);
                } else { //as soon as potentialReferenceOutputs > 1 we need to go fishing
                    strReference.clear(); // avoid leaving strReference populated for sanity
                    referenceFound = false;
                    if (msc_debug_parser_data) PrintToLog("More than one potential reference candidate, blanking strReference, need to go fishing\n");
                }
            }
        }
        if (!referenceFound) { // do we have a reference now? or do we need to dig deeper
            if (msc_debug_parser_data) PrintToLog("Reference has not been found yet, going fishing\n");
            for (unsigned k = 0; k < address_data.size(); ++k) {
                const std::string& addr = address_data[k];
                if (addr != exodus_address) { // removed strSender restriction, not to spec
                    if (addr == strSender && !changeRemoved) {
                        changeRemoved = true; // per spec ignore first output to sender as change if multiple possible ref addresses
                        if (msc_debug_parser_data) PrintToLog("Removed change\n");
                    } else {
                        strReference = addr; // this may be set several times, but last time will be highest vout
                        if (msc_debug_parser_data) PrintToLog("Resetting strReference as follows: %s \n ", strReference);
                    }
                }
            }
        }
        if (msc_debug_parser_data) PrintToLog("Ending reference identification\nFinal decision on reference identification is: %s\n", strReference);

        // ### CLASS B SPECIFIC PARSING ###
        if (omniClass == OMNI_CLASS_B) {
            std::vector<std::string> multisig_script_data;

            // ### POPULATE MULTISIG SCRIPT DATA ###
            for (unsigned int i = 0; i < wtx.vout.size(); ++i) {
                TxoutType whichType;
                std::vector<CTxDestination> vDest;
                int nRequired;
                if (msc_debug_script) PrintToLog("scriptPubKey: %s\n", HexStr(wtx.vout[i].scriptPubKey));
                if (!ExtractDestinations(wtx.vout[i].scriptPubKey, whichType, vDest, nRequired)) {
                    continue;
                }
                if (whichType == TxoutType::MULTISIG) {
                    if (msc_debug_script) {
                        PrintToLog(" >> multisig: ");
                        for(const CTxDestination& dest : vDest) {
                            PrintToLog("%s ; ", EncodeDestination(dest));
                        }
                        PrintToLog("\n");
                    }
                    // ignore first public key, as it should belong to the sender
                    // and it be used to avoid the creation of unspendable dust
                    GetScriptPushes(wtx.vout[i].scriptPubKey, multisig_script_data, true);
                }
            }

            // The number of packets is limited to MAX_PACKETS,
            // which allows, at least in theory, to add 1 byte
            // sequence numbers to each packet.

            // Transactions with more than MAX_PACKET packets
            // are not invalidated, but trimmed.

            unsigned int nPackets = multisig_script_data.size();
            if (nPackets > MAX_PACKETS) {
                nPackets = MAX_PACKETS;
                PrintToLog("limiting number of packets to %d [extracted=%d]\n", nPackets, multisig_script_data.size());
            }

            // ### PREPARE A FEW VARS ###
            std::string strObfuscatedHashes[1+MAX_SHA256_OBFUSCATION_TIMES];
            PrepareObfuscatedHashes(strSender, 1+nPackets, strObfuscatedHashes);
            unsigned char packets[MAX_PACKETS][32];
            unsigned int mdata_count = 0;  // multisig data count

            // ### DEOBFUSCATE MULTISIG PACKETS ###
            for (unsigned int k = 0; k < nPackets; ++k) {
                assert(mdata_count < MAX_PACKETS);
                assert(mdata_count < MAX_SHA256_OBFUSCATION_TIMES);

                std::vector<unsigned char> hash = ParseHex(strObfuscatedHashes[mdata_count+1]);
                std::vector<unsigned char> packet = ParseHex(multisig_script_data[k].substr(2*1,2*PACKET_SIZE));
                for (unsigned int i = 0; i < packet.size(); i++) { // this is a data packet, must deobfuscate now
                    packet[i] ^= hash[i];
                }
                memcpy(&packets[mdata_count], &packet[0], PACKET_SIZE);
                ++mdata_count;

                if (msc_debug_parser_data) {
                    CPubKey key(ParseHex(multisig_script_data[k]));
                    std::string strAddress = EncodeDestination(PKHash(key));
                    PrintToLog("multisig_data[%d]:%s: %s\n", k, multisig_script_data[k], strAddress);
                }
                if (msc_debug_parser) {
                    if (!packet.empty()) {
                        std::string strPacket = HexStr(packet.begin(), packet.end());
                        PrintToLog("packet #%d: %s\n", mdata_count, strPacket);
                    }
                }
            }
            packet_size = mdata_count * (PACKET_SIZE - 1);
            assert(packet_size <= sizeof(single_pkt));

            // ### FINALIZE CLASS B ###
            for (unsigned int m = 0; m < mdata_count; ++m) { // now decode mastercoin packets
                if (msc_debug_parser) PrintToLog("m=%d: %s\n", m, HexStr(packets[m], PACKET_SIZE + packets[m]));

                // check to ensure the sequence numbers are sequential and begin with 01 !
                if (1 + m != packets[m][0]) {
                    if (msc_debug_spec) PrintToLog("Error: non-sequential seqnum ! expected=%d, got=%d\n", 1+m, packets[m][0]);
                }

                memcpy(m*(PACKET_SIZE-1)+single_pkt, 1+packets[m], PACKET_SIZE-1); // now ignoring sequence numbers for Class B packets
            }
        }

        // ### CLASS C SPECIFIC PARSING ###
        if (omniClass == OMNI_CLASS_C) {
            std::vector<std::string> op_return_script_data;

            // ### POPULATE OP RETURN SCRIPT DATA ###
            for (unsigned int n = 0; n < wtx.vout.size(); ++n) {
                TxoutType whichType;
                if (!GetOutputType(wtx.vout[n].scriptPubKey, whichType)) {
                    continue;
                }
                if (!IsAllowedOutputType(whichType, nBlock)) {
                    continue;
                }
                if (whichType == TxoutType::NULL_DATA) {
                    // only consider outputs, which are explicitly tagged
                    std::vector<std::string> vstrPushes;
                    if (!GetScriptPushes(wtx.vout[n].scriptPubKey, vstrPushes)) {
                        continue;
                    }
                    // TODO: maybe encapsulate the following sort of messy code
                    if (!vstrPushes.empty()) {
                        std::vector<unsigned char> vchMarker = GetOmMarker();
                        std::vector<unsigned char> vchPushed = ParseHex(vstrPushes[0]);
                        if (vchPushed.size() < vchMarker.size()) {
                            continue;
                        }
                        if (std::equal(vchMarker.begin(), vchMarker.end(), vchPushed.begin())) {
                            size_t sizeHex = vchMarker.size() * 2;
                            // strip out the marker at the very beginning
                            vstrPushes[0] = vstrPushes[0].substr(sizeHex);
                            // add the data to the rest
                            op_return_script_data.insert(op_return_script_data.end(), vstrPushes.begin(), vstrPushes.end());

                            if (msc_debug_parser_data) {
                                PrintToLog("Class C transaction detected: %s parsed to %s at vout %d\n", wtx.GetHash().GetHex(), vstrPushes[0], n);
                            }
                        }
                    }
                }
            }
            // ### EXTRACT PAYLOAD FOR CLASS C ###
            for (unsigned int n = 0; n < op_return_script_data.size(); ++n) {
                if (!op_return_script_data[n].empty()) {
                    assert(IsHex(op_return_script_data[n])); // via GetScriptPushes()
                    std::vector<unsigned char> vch = ParseHex(op_return_script_data[n]);
                    unsigned int payload_size = vch.size();
                    if (packet_size + payload_size > MAX_PACKETS * PACKET_SIZE) {
                        payload_size = MAX_PACKETS * PACKET_SIZE - packet_size;
                        PrintToLog("limiting payload size to %d byte\n", packet_size + payload_size);
                    }
                    if (payload_size > 0) {
                        memcpy(single_pkt+packet_size, &vch[0], payload_size);
                        packet_size += payload_size;
                    }
                    if (MAX_PACKETS * PACKET_SIZE == packet_size) {
                        break;
                    }
                }
            }
        }
    }

    // ### SET MP TX INFO ###
    if (msc_debug_verbose) PrintToLog("single_pkt: %s\n", HexStr(single_pkt, packet_size + single_pkt));
    mp_tx.Set(strSender, strReference, 0, wtx.GetHash(), nBlock, idx, (unsigned char *)&single_pkt, packet_size, omniClass, (inAll-outAll));

    // TODO: the following is a bit awful
    // Provide a hint for DEx payments
    if (omniClass == OMNI_CLASS_A && packet_size == 0) {
        return 1;
    }

    return 0;
}

/**
 * Provides access to parseTransaction in read-only mode.
 */
int ParseTransaction(CCoinsViewCache& view, const CTransaction& tx, int nBlock, unsigned int idx, CMPTransaction& mptx, unsigned int nTime)
{
    // Read-only RPC / activation reload of a confirmed transaction: bind the
    // same undo record the block parser uses, so a spent prevout can still
    // be resolved without -txindex. Bind only when this exact tx is in the
    // block: undo records are positional and carry no outpoints.
    // Unconfirmed lookups keep nBlock <= 0.
    ConfirmedTxLookupScope lookup;
    if (nBlock > 0 && omniValidationInterface) {
        const CBlockIndex* pindex = GetActiveChain()[nBlock];
        if (pindex != nullptr) {
            lookup.Bind(pindex, tx, idx, /*idx_verified=*/false);
        } else {
            lookup.Unbind();
        }
    } else {
        lookup.Unbind();
    }
    return parseTransaction(true, view, tx, nBlock, idx, mptx, nTime);
}

/**
 * Handles potential DEx payments.
 *
 * Note: must *not* be called outside of the transaction handler, and it does not
 * check, if a transaction marker exists.
 *
 * @return True, if valid
 */
static bool HandleDExPayments(const CTransaction& tx, int nBlock, const std::string& strSender)
{
    int count = 0;

    for (unsigned int n = 0; n < tx.vout.size(); ++n) {
        CTxDestination dest;
        if (ExtractDestination(tx.vout[n].scriptPubKey, dest)) {
            if (dest == ExodusAddress()) {
                continue;
            }
            std::string strAddress = EncodeDestination(dest);
            if (msc_debug_parser_dex) PrintToLog("payment #%d %s %s\n", count, strAddress, FormatIndivisibleMP(tx.vout[n].nValue));

            // check everything and pay BTC for the property we are buying here...
            if (0 == DEx_payment(tx.GetHash(), n, strAddress, strSender, tx.vout[n].nValue, nBlock)) ++count;
        }
    }

    return (count > 0);
}

/**
 * Handles potential Exodus crowdsale purchases.
 *
 * Note: must *not* be called outside of the transaction handler, and it does not
 * check, if a transaction marker exists.
 *
 * @return True, if it was a valid purchase
 */
static bool HandleExodusPurchase(const CTransaction& tx, int nBlock, const std::string& strSender, unsigned int nTime)
{
    int64_t amountInvested = 0;

    for (unsigned int n = 0; n < tx.vout.size(); ++n) {
        CTxDestination dest;
        if (ExtractDestination(tx.vout[n].scriptPubKey, dest)) {
            if (dest == ExodusCrowdsaleAddress(nBlock)) {
                amountInvested = tx.vout[n].nValue;
                break; // TODO: maybe sum all values
            }
        }
    }

    if (0 < amountInvested) {
        return TXExodusFundraiser(tx, strSender, amountInvested, nBlock, nTime);
    }

    return false;
}

/**
 * Clears the state of the system.
 */
void clear_all_state()
{
    PrintToLog("Clearing all state..\n");
    LOCK2(cs_tally, cs_pending);

    // Memory based storage
    mp_tally_map.clear();
    my_offers.clear();
    my_accepts.clear();
    my_crowds.clear();
    metadex.clear();
    my_pending.clear();
    ResetConsensusParams();
    ClearActivations();
    ClearAlerts();
    ClearFreezeState();

    // LevelDB based storage
    pDbSpInfo->Clear();
    pDbTransactionList->Clear();
    pDbStoList->Clear();
    pDbTradeList->Clear();
    pDbTransaction->Clear();
    pDbFeeCache->Clear();
    pDbFeeHistory->Clear();
    pDbNFT->Clear();
    pDbAddress->Clear();
    pCoinsCache->Clear();
    assert(pDbTransactionList->setDBVersion() == DB_VERSION); // new set of databases, set DB version
    exodus_prev = 0;
}

using activation = std::pair<std::pair<int, uint32_t>, uint256>;

static void ProcessActivations(int blockHeight, const std::vector<activation>& activations)
{
    int txnsLoaded = 0;
    CCoinsViewCacheOnly view;
    for (const auto& [_, hash] : activations) {
        int wtxBlock;
        CTransactionRef wtx;
        CMPTransaction mp_obj;

        if (!GetTransaction(hash, wtx, wtxBlock)) {
            PrintToLog("ERROR: While loading activation transaction %s: tx in levelDB but does not exist.\n", hash.GetHex());
            continue;
        }
        if (wtxBlock > blockHeight) {
            continue;
        }
        if (0 != ParseTransaction(view, *wtx, wtxBlock, 0, mp_obj)) {
            PrintToLog("ERROR: While loading activation transaction %s: failed ParseTransaction.\n", hash.GetHex());
            continue;
        }
        if (!mp_obj.interpret_Transaction()) {
            PrintToLog("ERROR: While loading activation transaction %s: failed interpret_Transaction.\n", hash.GetHex());
            continue;
        }
        // alert
        if (OMNICORE_MESSAGE_TYPE_ALERT == mp_obj.getType()) {
            if (!CheckAlertAuthorization(mp_obj.getSender())) {
                PrintToLog("ERROR: While loading alert %s: sender is not authorized to send alerts.\n", mp_obj.getHash().GetHex());
                continue;
            }
            if (mp_obj.getAlertType() == 65535) { // set alert type to FFFF to clear previously sent alerts
                DeleteAlerts(mp_obj.getSender());
            } else {
                AddAlert(mp_obj.getSender(), mp_obj.getAlertType(), mp_obj.getAlertExpiry(), mp_obj.getAlertMessage());
            }
            continue;
        }
        // activations
        if (OMNICORE_MESSAGE_TYPE_ACTIVATION == mp_obj.getType()) {
            mp_obj.unlockLogic();
            if (0 != mp_obj.interpretPacket()) {
                PrintToLog("ERROR: While loading activation transaction %s: non-zero return from interpretPacket\n", mp_obj.getHash().GetHex());
            }
            continue;
        }
        //freezes
        if (MSC_TYPE_FREEZE_PROPERTY_TOKENS == mp_obj.getType() || MSC_TYPE_UNFREEZE_PROPERTY_TOKENS == mp_obj.getType()
        || MSC_TYPE_ENABLE_FREEZING == mp_obj.getType() || MSC_TYPE_DISABLE_FREEZING == mp_obj.getType()) {
            mp_obj.unlockLogic();
            if (0 != mp_obj.interpretPacket()) {
                PrintToLog("ERROR: While loading freeze transaction %s: non-zero return from interpretPacket\n", mp_obj.getHash().GetHex());
            } else {
                txnsLoaded++;
            }
        }
    }

    if (auto pBlockIndex = GetActiveChain()[blockHeight - 1]) {
        CheckExpiredAlerts(blockHeight, pBlockIndex->GetBlockTime());
    }

    CheckLiveActivations(blockHeight);

    // This alert never expires as long as custom activations are used
    if (gArgs.IsArgSet("-omniactivationallowsender") || gArgs.IsArgSet("-omniactivationignoresender")) {
        AddAlert("omnicore", ALERT_CLIENT_VERSION_EXPIRY, std::numeric_limits<uint32_t>::max(),
                 "Authorization for feature activation has been modified.  Data provided by this client should not be trusted.");
    }

    if (blockHeight > 497000 && !isNonMainNet()) {
        assert(txnsLoaded >= 2); // sanity check against a failure to properly load the freeze state
    }
}

/**
 * Checks that an Omni LevelDB database was opened, and reports a clear
 * startup error otherwise.
 *
 * Continuing without the database would leave Omni Core half-initialized, so
 * the caller is expected to abort startup when this returns false.
 *
 * @return True, if the database is open
 */
static bool CheckOmniDatabaseOpened(const CDBBase* db, const fs::path& path)
{
    if (db && db->IsOpen()) return true;

    const std::string status = db ? db->GetOpenStatus().ToString() : "not created";
    std::string hint;
    // LevelDB reports lock contention as "IO error: lock <path>/LOCK: ...". Other errors on the
    // LOCK file, such as "IO error: <path>/LOCK: Permission denied", are not lock contention.
    if (status.find("IO error: lock ") != std::string::npos) {
        hint = " The database is locked by another process, for example another Omni Core instance using the "
               "same files. Stop that process and try again.";
    }
    const std::string msg = strprintf("Failed to open the Omni Layer database %s: %s.%s It is unsafe to continue.",
                                      fs::PathToString(path), status, hint);
    PrintToLog("%s\n", msg);
    InitError(Untranslated(msg));
    return false;
}

/**
 * Global handler to initialize Omni Core.
 *
 * @return An exit code, indicating success or failure
 */
int mastercore_init(node::NodeContext& node)
{
    LOCK(cs_tally);
    ResetOmniParseState();

    PrintToConsole("Initializing Omni Core v%s [%s]\n", OmniCoreVersion(), Params().NetworkIDString());
    PrintToLog("\nInitializing Omni Core v%s [%s]\n", OmniCoreVersion(), Params().NetworkIDString());
    PrintToLog("Startup time: %s\n", FormatISO8601DateTime(GetTime()));

    InitDebugLogLevels();
    ShrinkDebugLog();

    if (isNonMainNet()) {
        exodus_address = exodus_testnet;
    }

    // check for --autocommit option and set transaction commit flag accordingly
    if (!gArgs.GetBoolArg("-autocommit", true)) {
        PrintToLog("Process was started with --autocommit set to false. "
                   "Created Omni transactions will not be committed to wallet or broadcast.\n");
        autoCommit = false;
    }

    bool startClean = false;
    bool fWipe = node::fReindex;
    const auto& data_dir = gArgs.GetDataDirNet();
    // check for --startclean option and delete MP_ folders if present
    if (gArgs.GetBoolArg("-startclean", false)) {
        PrintToLog("Process was started with --startclean option, attempting to clear persistence files..\n");
        try {
            fs::path persistPath = data_dir / "MP_persist";
            if (fs::exists(persistPath)) fs::remove_all(persistPath);
            fWipe = startClean = true;
        } catch (const fs::filesystem_error& e) {
            PrintToLog("Failed to delete persistence folders: %s\n", e.what());
            PrintToConsole("Failed to delete persistence folders: %s\n", e.what());
        }
    }

    pDbTradeList = new CMPTradeList(data_dir / "MP_tradelist", fWipe);
    pDbStoList = new CMPSTOList(data_dir / "MP_stolist", fWipe);
    pDbTransactionList = new CMPTxList(data_dir / "MP_txlist", fWipe);
    pDbSpInfo = new CMPSPInfo(data_dir / "MP_spinfo", fWipe);
    pDbTransaction = new COmniTransactionDB(data_dir / "Omni_TXDB", fWipe);
    pDbFeeCache = new COmniFeeCache(data_dir / "OMNI_feecache", fWipe);
    pDbFeeHistory = new COmniFeeHistory(data_dir / "OMNI_feehistory", fWipe);
    pDbNFT = new CMPNonFungibleTokensDB(data_dir / "OMNI_nftdb", fWipe);
    pDbAddress = new COmniAddressDB(data_dir / "OMNI_addressindex", fWipe);

    const std::pair<const CDBBase*, fs::path> databases[] = {
        {pDbTradeList, data_dir / "MP_tradelist"},
        {pDbStoList, data_dir / "MP_stolist"},
        {pDbTransactionList, data_dir / "MP_txlist"},
        {pDbSpInfo, data_dir / "MP_spinfo"},
        {pDbTransaction, data_dir / "Omni_TXDB"},
        {pDbFeeCache, data_dir / "OMNI_feecache"},
        {pDbFeeHistory, data_dir / "OMNI_feehistory"},
        {pDbNFT, data_dir / "OMNI_nftdb"},
        {pDbAddress, data_dir / "OMNI_addressindex"},
    };
    for (const auto& [db, path] : databases) {
        if (!CheckOmniDatabaseOpened(db, path)) return 1;
    }

    pathStateFiles = data_dir / "MP_persist";
    TryCreateDirectories(pathStateFiles);

    if (!pDbAddress->ReadFlag("addressindex", fAddressIndex)) {
        fAddressIndex = gArgs.GetBoolArg("-experimental-btc-balances", DEFAULT_ADDRINDEX);
        pDbAddress->WriteFlag("addressindex", fAddressIndex);
    }

    if (fAddressIndex != gArgs.GetBoolArg("-experimental-btc-balances", DEFAULT_ADDRINDEX)) {
        PrintToConsole("You need to rebuild the database using -reindex-chainstate to change -experimental-btc-balances\n");
    }

    // db version isn't set
    if (startClean || pDbTransactionList->getDBVersion() == 0) {
        assert(pDbTransactionList->setDBVersion() == DB_VERSION); // new set of databases, set DB version
    }

    auto wrongDBVersion = pDbTransactionList->getDBVersion() != DB_VERSION;
    int nWaterlineBlock = wrongDBVersion ? -1 : LoadMostRelevantInMemoryState();
    bool noPreviousState = (nWaterlineBlock <= 0);

    // consistency check
    bool inconsistentDb = !VerifyTransactionExistence(nWaterlineBlock);
    if (inconsistentDb || wrongDBVersion || noPreviousState) {
        nWaterlineBlock = -1; // force a clear_all_state and parse from start
    }

    if (nWaterlineBlock > 0) {
        PrintToConsole("Loading persistent state: OK [block %d]\n", nWaterlineBlock);
    } else {
        std::string strReason = "unknown";
        if (wrongDBVersion) strReason = "client version changed";
        if (noPreviousState) strReason = "no usable previous state found";
        if (startClean) strReason = "-startclean parameter used";
        if (inconsistentDb) strReason = "INCONSISTENT DB DETECTED!\n"
                                        "\n!!! WARNING !!!\n\n"
                                        "IF YOU ARE USING AN OVERLAY DB, YOU MAY NEED TO REPROCESS\n"
                                        "ALL OMNI LAYER TRANSACTIONS TO AVOID INCONSISTENCIES!\n"
                                        "\n!!! WARNING !!!";
        PrintToConsole("Loading persistent state: NONE (%s)\n", strReason);
    }

    if (inconsistentDb) {
        std::string strAlert("INCONSISTENT DB DETECTED! IF YOU ARE USING AN OVERLAY DB, YOU MAY NEED TO REPROCESS"
                             "ALL OMNI LAYER TRANSACTIONS TO AVOID INCONSISTENCIES!");
        AddAlert("omnicore", ALERT_CLIENT_VERSION_EXPIRY, std::numeric_limits<uint32_t>::max(), strAlert);
        DoWarning({strAlert, strAlert});
    }

    {
        LOCK(node.chainman->GetMutex());
        auto& activeChain = node.chainman->ActiveChainstate();
        pCoinsCache = new COmniCoinsCache(activeChain.CoinsDB(), data_dir / "OMNI_coinscache", fWipe);
        if (!CheckOmniDatabaseOpened(pCoinsCache, data_dir / "OMNI_coinscache")) return 1;
        omniValidationInterface = std::make_shared<COmniValidationInterface>();

        // empty blockchain or prior last record
        auto tip = activeChain.m_chain.Tip();
        if (!tip || tip->nHeight < nWaterlineBlock) {
            nWaterlineBlock = -1;
        }

        if (nWaterlineBlock < 0) {
            // persistence says we reparse!, nuke some stuff in case the partial loads left stale bits
            clear_all_state();
        }

        if (tip) {
            omniValidationInterface->Init(tip, nWaterlineBlock);
        }
    }

    const CBlockIndex* parsedTip = OmniLastFullyParsedBlock();
    const CBlockIndex* chainTip = omniValidationInterface ? omniValidationInterface->GetActiveChain().Tip() : nullptr;
    if (OmniConfirmedInputLookupFailed() || OmniStateIncomplete() || ShutdownRequested() ||
        (chainTip != nullptr && parsedTip != chainTip)) {
        const std::string msg = "Omni Core initialization stopped before confirmed-block catch-up finished. "
                                "Refusing to continue with incomplete Omni state.";
        PrintToLog("%s\n", msg);
        InitError(Untranslated(msg));
        return 1;
    }

    if (nWaterlineBlock >= ConsensusParams().GENESIS_BLOCK - 1) {
        // advance the waterline so that we start on the next unaccounted for block
        nWaterlineBlock += 1;

        // collect the real Exodus balances available at the snapshot time
        // redundant? do we need to show it both pre-parse and post-parse?  if so let's label the printfs accordingly
        if (msc_debug_exo) {
            int64_t exodus_balance = GetTokenBalance(exodus_address, OMNI_PROPERTY_MSC, BALANCE);
            PrintToLog("Exodus balance at start: %s\n", FormatDivisibleMP(exodus_balance));
        }

        // load feature activation messages from txlistdb and process them accordingly
        // load allerts and freeable properties
        std::vector<activation> activations;
        auto txs = pDbTransactionList->LoadValidTxs(nWaterlineBlock, {
                                                    MSC_TYPE_ENABLE_FREEZING,
                                                    MSC_TYPE_DISABLE_FREEZING,
                                                    MSC_TYPE_FREEZE_PROPERTY_TOKENS,
                                                    MSC_TYPE_UNFREEZE_PROPERTY_TOKENS,
                                                    OMNICORE_MESSAGE_TYPE_ACTIVATION,
                                                    OMNICORE_MESSAGE_TYPE_ALERT});
        for (auto& [txid, block] : txs) {
            auto txpos = pDbTransaction->FetchTransactionPosition(txid);
            activations.emplace_back(std::make_pair(block, txpos), txid);
        }
        std::sort(activations.begin(), activations.end());
        ProcessActivations(nWaterlineBlock, activations);

        // display Exodus balance
        int64_t exodus_balance = GetTokenBalance(exodus_address, OMNI_PROPERTY_MSC, BALANCE);
        PrintToLog("Exodus balance after initialization: %s\n", FormatDivisibleMP(exodus_balance));
    }

    fOmniSafeAddresses = gArgs.GetBoolArg("-omnisafeaddresses", MainNet());

    // Class C payloads must fit into -datacarriersize. Since Bitcoin Core 24,
    // the relay limit lives in the mempool options, so set the global value
    // used by the Omni Layer here.
    nMaxDatacarrierBytes = gArgs.GetIntArg("-datacarriersize", MAX_OP_RETURN_RELAY);

    RegisterSharedValidationInterface(omniValidationInterface);

    PrintToConsole("Omni Core initialization completed\n");

    InitWallets(node);

    CheckWalletUpdate();

    return 0;
}

/**
 * Global handler to shut down Omni Core.
 *
 * In particular, the LevelDB databases of the global state objects are closed
 * properly.
 *
 * @return An exit code, indicating success or failure
 */
int mastercore_shutdown()
{
    if (omniValidationInterface) {
        UnregisterSharedValidationInterface(omniValidationInterface);
        if (OmniStateIncomplete()) {
            // A half-parsed block, or a confirmed input that could not be
            // resolved, must not advance the persisted watermark.
            PrintToLog("Omni state is incomplete; not persisting and removing MP_persist\n");
            InvalidateOmniPersist();
        } else {
            const CBlockIndex* blockIndex = OmniLastFullyParsedBlock();
            if (blockIndex && blockIndex->nHeight > ConsensusParams().GENESIS_BLOCK) {
                PersistInMemoryState(blockIndex);
            }
        }
        omniValidationInterface.reset();
    }
    if (pDbTransactionList) {
        delete pDbTransactionList;
        pDbTransactionList = nullptr;
    }
    if (pDbTradeList) {
        delete pDbTradeList;
        pDbTradeList = nullptr;
    }
    if (pDbStoList) {
        delete pDbStoList;
        pDbStoList = nullptr;
    }
    if (pDbSpInfo) {
        delete pDbSpInfo;
        pDbSpInfo = nullptr;
    }
    if (pDbTransaction) {
        delete pDbTransaction;
        pDbTransaction = nullptr;
    }
    if (pDbFeeCache) {
        delete pDbFeeCache;
        pDbFeeCache = nullptr;
    }
    if (pDbFeeHistory) {
        delete pDbFeeHistory;
        pDbFeeHistory = nullptr;
    }
    if (pDbNFT) {
        delete pDbNFT;
        pDbNFT = nullptr;
    }
    if (pDbAddress) {
        delete pDbAddress;
        pDbAddress = nullptr;
    }
    if (pCoinsCache) {
        delete pCoinsCache;
        pCoinsCache = nullptr;
    }

    PrintToLog("\nOmni Core shutdown completed\n");
    PrintToLog("Shutdown time: %s\n", FormatISO8601DateTime(GetTime()));

    PrintToConsole("Omni Core shutdown completed\n");

    CloseLogFile();

    return 0;
}

namespace mastercore {
extern std::atomic_bool pendingAdded;
}

/**
 * This handler is called for every new transaction that comes in (actually in block parsing loop).
 *
 * @return True, if the transaction was an Exodus purchase, DEx payment or a valid Omni transaction
 */
bool ProcessTransaction(CCoinsViewCache& view, const CTransaction& tx, unsigned int idx, const CBlockIndex* pBlockIndex)
{
    if (pendingAdded.load(std::memory_order_consume)) {
        // clear pending, if any
        // NOTE1: Every incoming TX is checked, not just MP-ones because:
        // if for some reason the incoming TX doesn't pass our parser validation steps successfully, I'd still want to clear pending amounts for that TX.
        // NOTE2: Plus I wanna clear the amount before that TX is parsed by our protocol, in case we ever consider pending amounts in internal calculations.
        PendingDelete(tx.GetHash());
    }

    int nBlock = pBlockIndex->nHeight;
    int64_t nBlockTime = pBlockIndex->GetBlockTime();
    CMPTransaction mp_obj;
    mp_obj.unlockLogic();
    bool fFoundTx = false;

    // Bind this confirmed transaction so GetCoin can fall back to the
    // block undo record when the live coins sources miss.
    ConfirmedTxLookupScope lookup;
    lookup.Bind(pBlockIndex, tx, idx);

    int pop_ret = parseTransaction(false, view, tx, nBlock, idx, mp_obj, nBlockTime);
    if (pop_ret == -101) {
        // A confirmed Omni transaction whose inputs cannot be resolved must
        // not be skipped: advancing the waterline would drop a valid tx and
        // diverge from a node that parsed the same block live.
        const std::string msg = strprintf(
            "Omni Core cannot resolve inputs for confirmed transaction %s in block %d. "
            "Refusing to skip the transaction and advance Omni state. "
            "Shutting down; check block undo data and disk health, then restart.",
            tx.GetHash().GetHex(), nBlock);
        HaltOnUnresolvedConfirmedInput(msg);
        return false;
    }
    if (pop_ret >= 0) {
        assert(mp_obj.getEncodingClass() != NO_MARKER);
        assert(mp_obj.getSender().empty() == false);

        // extra iteration of the outputs for every transaction, not needed on mainnet after Exodus closed
        const CConsensusParams& params = ConsensusParams();
        if (isNonMainNet() || nBlock <= params.LAST_EXODUS_BLOCK) {
            fFoundTx |= HandleExodusPurchase(tx, nBlock, mp_obj.getSender(), nBlockTime);
        }

        if (pop_ret > 0) {
            assert(mp_obj.getEncodingClass() == OMNI_CLASS_A);
            assert(mp_obj.getPayload().empty() == true);

            pCoinsCache->AddInputs(tx.vin);
            fFoundTx |= HandleDExPayments(tx, nBlock, mp_obj.getSender());
            pDbTransaction->RecordTransaction(tx, nBlock, idx, pop_ret);
        } else {
            int interp_ret = mp_obj.interpretPacket();
            if (interp_ret) PrintToLog("!!! interpretPacket() returned %d !!!\n", interp_ret);

            // Only structurally valid transactions get recorded in levelDB
            // PKT_ERROR - 2 = interpret_Transaction failed, structurally invalid payload
            if (interp_ret != PKT_ERROR - 2) {
                pCoinsCache->AddInputs(tx.vin);
                bool bValid = (0 <= interp_ret);
                pDbTransactionList->recordTX(tx.GetHash(), bValid, nBlock, mp_obj.getType(), mp_obj.getNewAmount());
                pDbTransaction->RecordTransaction(tx, nBlock, idx, interp_ret);
            }
            fFoundTx |= (interp_ret == 0);
        }
    }

    pCoinsCache->AddCoins(tx, nBlock);

    if (fFoundTx && msc_debug_consensus_hash_every_transaction) {
        uint256 consensusHash = GetConsensusHash();
        PrintToLog("Consensus hash for transaction %s: %s\n", tx.GetHash().GetHex(), consensusHash.GetHex());
    }

    return fFoundTx;
}

/**
 * Determines, whether it is valid to use a Class C transaction for a given payload size.
 *
 * @param nDataSize The length of the payload
 * @return True, if Class C is enabled and the payload is small enough
 */
bool mastercore::UseEncodingClassC(size_t nDataSize)
{
    size_t nTotalSize = nDataSize + GetOmMarker().size(); // Marker "omni"
    bool fDataEnabled = gArgs.GetBoolArg("-datacarrier", true);
    int nBlockNow = GetHeight();
    if (!IsAllowedOutputType(TxoutType::NULL_DATA, nBlockNow)) {
        fDataEnabled = false;
    }
    return nTotalSize <= nMaxDatacarrierBytes && fDataEnabled;
}

/**
 * Returns the Exodus address.
 *
 * Main network:
 *   1EXoDusjGwvnjZUyKkxZ4UHEf77z6A5S4P
 *
 * Test network:
 *   mpexoDuSkGGqvqrkrjiFng38QPkJQVFyqv
 *
 * @return The Exodus address
 */
const CTxDestination ExodusAddress()
{
    if (isNonMainNet()) {
        static CTxDestination testAddress = DecodeDestination(exodus_testnet);
        return testAddress;
    } else {
        static CTxDestination mainAddress = DecodeDestination(exodus_mainnet);
        return mainAddress;
    }
}

/**
 * Returns the Exodus crowdsale address.
 *
 * Main network:
 *   1EXoDusjGwvnjZUyKkxZ4UHEf77z6A5S4P
 *
 * Test network:
 *   mpexoDuSkGGqvqrkrjiFng38QPkJQVFyqv (for blocks <  270775)
 *   moneyqMan7uh8FqdCA2BV5yZ8qVrc9ikLP (for blocks >= 270775)
 *
 * @return The Exodus fundraiser address
 */
const CTxDestination ExodusCrowdsaleAddress(int nBlock)
{
    if (MONEYMAN_TESTNET_BLOCK <= nBlock && isNonMainNet()) {
        static CTxDestination moneyAddress = DecodeDestination(getmoney_testnet);
        return moneyAddress;
    }
    else if (MONEYMAN_REGTEST_BLOCK <= nBlock && RegTest()) {
        static CTxDestination moneyAddress = DecodeDestination(getmoney_testnet);
        return moneyAddress;
    }

    return ExodusAddress();
}

/**
 * @return The marker for class C transactions.
 */
const std::vector<unsigned char> GetOmMarker()
{
    static std::vector<unsigned char> pch{0x6f, 0x6d, 0x6e, 0x69}; // Hex-encoded: "omni"
    return pch;
}

/**
 * Return transaction in txOut, and if it was found inside a block, its hash is placed in hashBlock.
 * If blockIndex is provided, the transaction is fetched from the corresponding block.
 */
bool GetTransaction(const uint256& hash, CTransactionRef& txOut, int& blockHeight)
{
    blockHeight = 0;
    txOut = mastercore::GetMempoolTransaction(hash);
    return txOut || pDbTransaction->GetTransaction(hash, txOut, blockHeight);
}

bool GetCoin(const COutPoint& outpoint, Coin& coin)
{
    // Unbound lookups (mempool, raw decode) keep the historical order:
    // Omni coins cache, including the flushed chainstate snapshot, then
    // the mempool / Omni TXDB fallback in GetTransaction.
    // Undo data is consulted only while a confirmed block is bound.
    if (WITH_LOCK(cs_tally, return pCoinsCache->GetCoin(outpoint, coin))) {
        return true;
    }
    int blockHeight;
    CTransactionRef tx;
    if (GetTransaction(outpoint.hash, tx, blockHeight)) {
        if (tx->vout.size() > outpoint.n) {
            coin = Coin{tx->vout[outpoint.n], blockHeight, false};
            coin.nHeight == 0 && (coin.nHeight = MEMPOOL_HEIGHT);
            return true;
        }
    }
    // Confirmed-block catch-up: the tip UTXO set has already spent this
    // prevout, Omni never recorded the creating transaction, and -txindex
    // is off. The undo data of the spending block still carries the coin.
    if (g_confirmed_block_undo.tx_for_lookup != nullptr &&
        GetCoinFromConfirmedUndo(*g_confirmed_block_undo.tx_for_lookup,
                                 outpoint, coin)) {
        return true;
    }
    PrintToLog("%s(): ERROR: failed to get input %s:%u - not in coins cache, Omni_TXDB, or confirmed block undo data\n",
               __func__, outpoint.hash.ToString(), outpoint.n);
    return false;
}

CCoinsView CCoinsViewCacheOnly::noBase;
