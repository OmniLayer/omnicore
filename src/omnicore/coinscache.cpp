
#include <chain.h>
#include <primitives/transaction.h>
#include <txdb.h>
#include <uint256.h>
#include <util/system.h>

#include <omnicore/coinscache.h>
#include <omnicore/log.h>
#include <omnicore/omnicore.h>

namespace {
//! Fixed in-memory ceiling while Omni parses below the chainstate tip.
//! One block may exceed this until the block finishes; the next block then
//! starts from a cache no larger than the bound.
constexpr size_t DEFAULT_OMNI_COINS_CACHE_LIMIT = 65536;

size_t OmniCoinsCacheLimit()
{
    // Hidden debug override so a regtest can force eviction. Negative means
    // the compiled default. Zero clears the in-memory cache after the block.
    const int64_t override_limit = gArgs.GetIntArg("-omnidebugcoinscachelimit", -1);
    if (override_limit >= 0) {
        return static_cast<size_t>(override_limit);
    }
    return DEFAULT_OMNI_COINS_CACHE_LIMIT;
}
} // namespace

namespace {
//! Chainstate DB key for the flushed best block. Must match src/txdb.cpp.
constexpr uint8_t DB_BEST_BLOCK{'B'};
} // namespace

COmniCoinsCache::COmniCoinsCache(CCoinsViewDB& db, const fs::path& path, bool fWipe) : coinsDB(db)
{
    UpdateSnapshot();
    cacheBuiltFromSnapshot = true;
    leveldb::Status status = Open(path, fWipe);
    PrintToConsole("Loading coins cache database: %s\n", status.ToString());
}

void COmniCoinsCache::UpdateSnapshot()
{
    if (snapshot) {
        coinsDB.m_db->pdb->ReleaseSnapshot(snapshot);
    }
    snapshot = coinsDB.m_db->pdb->GetSnapshot();
    snapshotBestBlock.SetNull();
    if (snapshot != nullptr) {
        // Read through this snapshot so the watermark matches the coins
        // GetCoin will see, even if the live DB has flushed further.
        coinsDB.m_db->Read(DB_BEST_BLOCK, snapshotBestBlock, snapshot);
    }
}

COmniCoinsCache::~COmniCoinsCache()
{
    // coinsDB is already closed here, snapshot is released
    if (msc_debug_persistence) PrintToLog("COmniCoinsCache closed\n");
}

struct CCoinKey {
    const COutPoint& outpoint;
    static constexpr uint8_t prefix = 'c';
    SERIALIZE_METHODS(CCoinKey, obj) {
        READWRITE(obj.outpoint.hash);
        READWRITE(VARINT(obj.outpoint.n));
    }
};

/** Stores inputs to the database. */
void COmniCoinsCache::AddInputs(const std::vector<CTxIn>& vin)
{
    Coin coin;
    CDBWriteBatch batch;
    for (auto& txin : vin) {
        // Use the same lookup as parsing. After a below-tip trim, a spent
        // prevout is gone from the in-memory cache and from the tip UTXO
        // snapshot; confirmed parsing still has the block undo record bound.
        if (::GetCoin(txin.prevout, coin)) {
            batch.Write(CCoinKey{txin.prevout}, coin);
        }
    }
    WriteBatch(batch);
}

/** Stores coins to the cache. */
void COmniCoinsCache::AddCoins(const CTransaction& tx, int block)
{
    for (auto& txin : tx.vin) {
        Uncache(txin.prevout);
    }
    for (auto i = 0u; i < tx.vout.size(); ++i) {
        AddCoin({tx.GetHash(), i}, Coin(tx.vout[i], block, false));
    }
}

/** Stores coin to the cache. */
void COmniCoinsCache::AddCoin(const COutPoint& outpoint, Coin&& coin)
{
    cacheCoins.insert_or_assign(outpoint, std::move(coin));
}

/** Deletes coins from the cache. */
void COmniCoinsCache::Uncache(const COutPoint& outpoint)
{
    cacheCoins.erase(outpoint);
}

struct CCoinEntry {
    const COutPoint& outpoint;
    static constexpr uint8_t DB_COIN{'C'}; // txdb.cpp
    SERIALIZE_METHODS(CCoinEntry, obj) {
        READWRITE(DB_COIN, obj.outpoint.hash);
        READWRITE(VARINT(obj.outpoint.n));
    }
};

/** Returns coin for given outpoint. */
bool COmniCoinsCache::GetCoin(const COutPoint& outpoint, Coin& coin) const
{
    auto it = cacheCoins.find(outpoint);
    if (it != cacheCoins.end() && !it->second.IsSpent()) {
        coin = it->second;
        return true;
    }
    return Read(CCoinKey{outpoint}, coin)
        || coinsDB.m_db->Read(CCoinEntry{outpoint}, coin, snapshot);
}

/** Block is added to the cache. */
void COmniCoinsCache::BlockCached(const CBlockIndex* pindex)
{
    if (pindex->GetBlockHash() == coinsDB.GetBestBlock()) {
        UpdateSnapshot();
        cacheCoins.clear();
        cacheBuiltFromSnapshot = snapshotBestBlock == pindex->GetBlockHash();
    }
}

void COmniCoinsCache::MarkCacheInconsistent()
{
    cacheBuiltFromSnapshot = false;
}

void COmniCoinsCache::BoundCacheBelowTip(const CBlockIndex* pindex)
{
    if (pindex == nullptr || !cacheBuiltFromSnapshot || snapshotBestBlock.IsNull()) {
        return;
    }
    if (pindex->GetBlockHash() == snapshotBestBlock) {
        return;
    }
    // The snapshot best block must still be on the active chain. After a
    // reorg the live DB, and a snapshot taken from it, can name an orphan.
    const CBlockIndex* psnapshot = OmniActiveChainBlockIndex(snapshotBestBlock);
    if (psnapshot == nullptr || pindex->nHeight >= psnapshot->nHeight) {
        return;
    }
    if (psnapshot->GetAncestor(pindex->nHeight) != pindex) {
        return;
    }
    const size_t limit = OmniCoinsCacheLimit();
    if (cacheCoins.size() <= limit) {
        return;
    }
    while (cacheCoins.size() > limit) {
        cacheCoins.erase(cacheCoins.begin());
    }
    PrintToLog("Omni coins cache trimmed to %u entries below the flushed chainstate best block\n",
               static_cast<unsigned>(limit));
}

/** Deletes all entries of the database and the cache. */
void COmniCoinsCache::Clear()
{
    CDBBase::Clear();
    UpdateSnapshot();
    cacheCoins.clear();
    cacheBuiltFromSnapshot = true;
}
