#ifndef BITCOIN_OMNICORE_WALLETFETCHTXS_H
#define BITCOIN_OMNICORE_WALLETFETCHTXS_H

class uint256;

namespace interfaces {
class Wallet;
} // namespace interfaces

#include <limits>
#include <map>
#include <string>

namespace mastercore
{
/** Returns an ordered list of Omni transactions that are relevant to the wallet. */
std::map<std::string, uint256> FetchWalletOmniTransactions(interfaces::Wallet& iWallet, unsigned int count, int startBlock = 0, int endBlock = std::numeric_limits<int>::max());
}

#endif // BITCOIN_OMNICORE_WALLETFETCHTXS_H
