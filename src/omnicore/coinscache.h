#ifndef BITCOIN_OMNICORE_COINSCACHE_H
#define BITCOIN_OMNICORE_COINSCACHE_H

#include <omnicore/dbbase.h>

#include <uint256.h>
#include <util/hasher.h>

#include <unordered_map>

class CBlockIndex;
class CCoinsViewDB;
class Coin;
class COutPoint;
class CTransaction;

/** LevelDB snapshot based storage for storing coins cache.
 */
class COmniCoinsCache : public CDBBase
{
    CCoinsViewDB& coinsDB;
    const leveldb::Snapshot* snapshot = nullptr;
    //! Best block recorded in `snapshot`. GetCoin reads coins through that
    //! snapshot, so eviction may use only this watermark, not a newer live DB tip.
    uint256 snapshotBestBlock;
    //! True only while cacheCoins has been built forward from snapshotBestBlock
    //! with no disconnect restoring coins the snapshot may not contain.
    bool cacheBuiltFromSnapshot = false;
    std::unordered_map<COutPoint, Coin, SaltedOutpointHasher> cacheCoins;

    /** Release old snapshot and take new one. */
    void UpdateSnapshot();

public:
    COmniCoinsCache(CCoinsViewDB& db, const fs::path& path, bool fWipe);
    virtual ~COmniCoinsCache();

    /** Deletes all entries of the database and the cache. */
    void Clear();

    /** Stores inputs to the database. */
    void AddInputs(const std::vector<CTxIn>& vin);

    /** Stores coins to the cache. */
    void AddCoins(const CTransaction& tx, int block);

    /** Stores coin to the cache. */
    void AddCoin(const COutPoint& outpoint, Coin&& coin);

    /** Deletes coins from the cache. */
    void Uncache(const COutPoint& outpoint);

    /** Returns coin for given outpoint. */
    bool GetCoin(const COutPoint& outpoint, Coin& coin) const;

    /** Block is added to the cache. */
    void BlockCached(const CBlockIndex* pindex);

    /**
     * A disconnect can restore coins that the current snapshot does not
     * contain. Trimming stays off until the cache is rebuilt from a snapshot.
     */
    void MarkCacheInconsistent();

    /**
     * Drop in-memory coins only when all of these hold:
     * - the cache was built forward from the snapshot GetCoin reads,
     * - that snapshot's best block is on the active chain,
     * - pindex is a strict ancestor of that snapshot best block.
     * An evicted coin is then either unspent in the snapshot, or spent by a
     * later block at or below the snapshot best block, whose undo data
     * confirmed parsing can read. Any other case leaves the cache alone.
     */
    uint256 GetSnapshotBestBlock() const { return snapshotBestBlock; }

    void BoundCacheBelowTip(const CBlockIndex* pindex, const CBlockIndex* psnapshot);
};

namespace mastercore
{
    //! LevelDB snapshot based storage for storing coins cache.
    extern COmniCoinsCache* pCoinsCache;
}

#endif // BITCOIN_OMNICORE_COINSCACHE_H

