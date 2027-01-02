#!/usr/bin/env python3
# Copyright (c) 2026 The Omni Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Regression: a bounded Omni coins cache must match an unbounded reparse.

A -startclean replay of an already-synced chain parses below the Bitcoin tip.
BlockCached does not clear the in-memory coins cache on that path, so the
cache used to grow with every historical output. The cache is trimmed only
when SyncToTip finishes a block, the cache was built from the snapshot
GetCoin reads, that snapshot's best block is on the active chain, and the
finished block is a strict ancestor of that snapshot best block. Spent
inputs that miss the trimmed cache must still resolve from block undo data,
including a spend of an output created earlier in the same block, and a
restart that resumes catch-up mid-chain.

Normal block connection must not trim, even when the flushed DB lags the tip.
Unconfirmed mempool decode and raw decode must still resolve inputs.
A reorg that leaves coinsDB naming an orphaned block must not trim during
the rewind replay, and an unconfirmed spend of a restored plain output must
still decode.

-txindex stays off. The hidden -omnidebugcoinscachelimit override forces
eviction on a short regtest chain. Limit 0 makes cross-block eviction
deterministic.
"""

import os

from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import assert_equal

EXODUS = "moneyqMan7uh8FqdCA2BV5yZ8qVrc9ikLP"
CACHE_LIMIT = 0


class OmniCoinsCacheBoundTest(BitcoinTestFramework):
    def set_test_params(self):
        self.num_nodes = 2
        self.setup_clean_chain = True
        # Default -txindex is off. Do not enable it.
        self.extra_args = [
            ["-omniactivationallowsender=any"],
            ["-omniactivationallowsender=any"],
        ]

    def mine(self, node, nblocks, address):
        node.generatetoaddress(nblocks, address, invalid_call=False)

    def spend_amount(self, node, plain, receiver, holder, amount, fee):
        payload = node.omni_createpayload_simplesend(1, amount)
        raw = node.omni_createrawtx_input("", plain["txid"], plain["vout"])
        raw = node.omni_createrawtx_opreturn(raw, payload)
        raw = node.omni_createrawtx_reference(raw, receiver, "0.00000546")
        raw = node.omni_createrawtx_change(
            raw,
            [{
                "txid": plain["txid"],
                "vout": plain["vout"],
                "scriptPubKey": plain["scriptPubKey"],
                "value": plain["amount"],
            }],
            holder,
            fee,
        )
        signed = node.signrawtransactionwithwallet(raw)
        assert_equal(signed["complete"], True)
        return node.sendrawtransaction(signed["hex"])

    def find_unspent(self, node, address, amount):
        for utxo in node.listunspent(0, 9999999, [address]):
            if abs(float(utxo["amount"]) - amount) < 1e-8:
                return utxo
        return None

    def snapshot(self, node, holder, recv_cross, recv_same, tx_cross, tx_same):
        node.syncwithvalidationinterfacequeue()
        consensus = node.omni_getcurrentconsensushash()
        return {
            "height": node.omni_getinfo()["block"],
            "consensushash": consensus["consensushash"],
            "blockhash": consensus["blockhash"],
            "holder": node.omni_getbalance(holder, 1)["balance"],
            "recv_cross": node.omni_getbalance(recv_cross, 1)["balance"],
            "recv_same": node.omni_getbalance(recv_same, 1)["balance"],
            "cross_valid": node.omni_gettransaction(tx_cross)["valid"],
            "same_valid": node.omni_gettransaction(tx_same)["valid"],
            "cross_payload": node.omni_getpayload(tx_cross)["payload"],
            "same_payload": node.omni_getpayload(tx_same)["payload"],
        }

    def assert_same_state(self, got, expected):
        assert_equal(got["height"], expected["height"])
        assert_equal(got["consensushash"], expected["consensushash"])
        assert_equal(got["blockhash"], expected["blockhash"])
        assert_equal(got["holder"], expected["holder"])
        assert_equal(got["recv_cross"], expected["recv_cross"])
        assert_equal(got["recv_same"], expected["recv_same"])
        assert_equal(got["cross_valid"], True)
        assert_equal(got["same_valid"], True)
        assert_equal(got["cross_payload"], expected["cross_payload"])
        assert_equal(got["same_payload"], expected["same_payload"])

    def trim_count(self, node):
        log_path = os.path.join(node.datadir, "regtest", "omnicore.log")
        needle = "Omni coins cache trimmed to %d entries below the flushed chainstate best block" % CACHE_LIMIT
        with open(log_path, encoding="utf8") as log:
            return log.read().count(needle)

    def run_test(self):
        node = self.nodes[0]
        node.createwallet(wallet_name="w0", descriptors=True)
        miner = node.getnewaddress(address_type="legacy")
        holder = node.getnewaddress(address_type="legacy")
        recv_cross = node.getnewaddress(address_type="legacy")
        recv_same = node.getnewaddress(address_type="legacy")
        self.mine(node, 120, miner)
        node.sendtoaddress(EXODUS, 1.0)
        node.sendtoaddress(holder, 2.0)
        self.mine(node, 1, miner)
        node.syncwithvalidationinterfacequeue()
        node.omni_send(miner, holder, 1, "10")
        self.mine(node, 1, miner)
        node.syncwithvalidationinterfacequeue()
        assert_equal(node.getindexinfo(), {})

        plain_cross = self.find_unspent(node, holder, 2.0)
        assert plain_cross is not None
        tx_cross = self.spend_amount(node, plain_cross, recv_cross, holder, "2", "0.0001")
        self.mine(node, 1, miner)
        node.syncwithvalidationinterfacequeue()
        assert_equal(node.omni_getbalance(recv_cross, 1)["balance"], "2.00000000")

        # Create a plain output and spend it in the same block.
        node.sendtoaddress(holder, 3.0)
        plain_same = self.find_unspent(node, holder, 3.0)
        assert plain_same is not None
        assert_equal(plain_same["confirmations"], 0)
        tx_same = self.spend_amount(node, plain_same, recv_same, holder, "3", "0.0001")
        same_block = node.generatetoaddress(1, miner, invalid_call=False)[0]
        block_txs = node.getblock(same_block)["tx"]
        assert plain_same["txid"] in block_txs
        assert tx_same in block_txs
        assert block_txs.index(plain_same["txid"]) < block_txs.index(tx_same)
        node.syncwithvalidationinterfacequeue()
        assert_equal(node.omni_gettransaction(tx_same)["valid"], True)
        assert_equal(node.omni_getbalance(recv_same, 1)["balance"], "3.00000000")

        # Extra blocks so a reparse below the flushed best block creates more
        # coins than the tiny bound. Live connection itself must not trim.
        self.mine(node, 12, miner)
        node.syncwithvalidationinterfacequeue()
        assert_equal(self.trim_count(node), 0)
        live = self.snapshot(node, holder, recv_cross, recv_same, tx_cross, tx_same)
        assert_equal(live["holder"], "5.00000000")
        tip = node.getblockcount()

        self.log.info("Live block connection with a tiny bound must not evict, and unconfirmed decode must still resolve")
        self.restart_node(0, extra_args=[
            "-omniactivationallowsender=any",
            "-omnidebugcoinscachelimit=%d" % CACHE_LIMIT,
        ])
        node = self.nodes[0]
        node.loadwallet("w0")
        node.syncwithvalidationinterfacequeue()
        live_trims = self.trim_count(node)
        assert_equal(live_trims, 0)
        # A confirmed plain output created after this restart is newer than the
        # flushed DB if the DB has not caught up. Mempool decode must still
        # resolve it. Also spend a parent that is itself still unconfirmed, so
        # the mempool fallback is covered.
        node.sendtoaddress(holder, 1.25)
        self.mine(node, 1, miner)
        node.syncwithvalidationinterfacequeue()
        plain_live = self.find_unspent(node, holder, 1.25)
        assert plain_live is not None
        assert plain_live["confirmations"] >= 1
        pending = self.spend_amount(node, plain_live, recv_cross, holder, "1", "0.0001")
        pending_raw = node.getrawtransaction(pending)
        decoded = node.omni_gettransaction(pending)
        assert_equal(decoded["txid"], pending)
        assert_equal(node.omni_getpayload(pending)["payload"], node.omni_createpayload_simplesend(1, "1"))
        raw_decoded = node.omni_decodetransaction(pending_raw)
        assert_equal(raw_decoded["txid"], pending)
        pending_ids = [entry["txid"] for entry in node.omni_listpendingtransactions()]
        assert pending in pending_ids

        parent = node.sendtoaddress(holder, 1.1)
        parent_utxo = None
        for utxo in node.listunspent(0, 0, [holder]):
            if utxo["txid"] == parent:
                parent_utxo = utxo
                break
        assert parent_utxo is not None
        child = self.spend_amount(node, parent_utxo, recv_same, holder, "1", "0.0001")
        child_decoded = node.omni_gettransaction(child)
        assert_equal(child_decoded["txid"], child)
        assert_equal(node.omni_decodetransaction(node.getrawtransaction(child))["txid"], child)
        self.mine(node, 1, miner)
        node.syncwithvalidationinterfacequeue()
        assert_equal(self.trim_count(node), live_trims)
        assert_equal(node.omni_gettransaction(pending)["valid"], True)
        assert_equal(node.omni_gettransaction(child)["valid"], True)
        # Restore the pre-decode balances expected by the replay checks below.
        # pending sent 1 MSC to recv_cross and child sent 1 MSC to recv_same.
        live = self.snapshot(node, holder, recv_cross, recv_same, tx_cross, tx_same)
        tip = node.getblockcount()

        self.log.info("Unbounded -startclean replay is the reference")
        self.restart_node(0, extra_args=[
            "-omniactivationallowsender=any",
            "-startclean",
        ])
        node = self.nodes[0]
        node.loadwallet("w0")
        unbounded = self.snapshot(node, holder, recv_cross, recv_same, tx_cross, tx_same)
        self.assert_same_state(unbounded, live)
        assert_equal(node.getindexinfo(), {})

        self.log.info("Tiny cache bound must replay to the same hashes and balances")
        self.restart_node(0, extra_args=[
            "-omniactivationallowsender=any",
            "-startclean",
            "-omnidebugcoinscachelimit=%d" % CACHE_LIMIT,
        ])
        node = self.nodes[0]
        node.loadwallet("w0")
        bounded = self.snapshot(node, holder, recv_cross, recv_same, tx_cross, tx_same)
        self.assert_same_state(bounded, unbounded)
        bounded_trims = self.trim_count(node)
        assert bounded_trims > live_trims
        assert_equal(node.getindexinfo(), {})

        self.log.info("Restart mid catch-up with the tiny bound")
        skip_height = tip + 1
        self.restart_node(0, extra_args=[
            "-omniactivationallowsender=any",
            "-omniunsafe_skipparseheight=%d" % skip_height,
            "-omnidebugcoinscachelimit=%d" % CACHE_LIMIT,
        ])
        node = self.nodes[0]
        node.loadwallet("w0")
        # Spend a confirmed plain output in the block Omni will skip, so the
        # restart has to catch that spend up. Stop on that block so shutdown
        # can persist the previous watermark and the restart resumes mid-chain.
        plain_late = None
        for utxo in node.listunspent(1, 9999999, [holder]):
            if float(utxo["amount"]) > 1.2:
                plain_late = utxo
                break
        assert plain_late is not None
        tx_late = self.spend_amount(node, plain_late, recv_cross, holder, "1", "0.0001")
        late_block = node.generatetoaddress(1, miner, invalid_call=False)[0]
        node.syncwithvalidationinterfacequeue()
        assert_equal(node.getblockcount(), skip_height)
        assert_equal(node.omni_getinfo()["block"], skip_height - 1)
        # Live connection of the skipped block must not trim, even with the tiny bound.
        assert_equal(self.trim_count(node), bounded_trims)
        self.stop_node(0)

        self.start_node(0, extra_args=[
            "-omniactivationallowsender=any",
            "-omnidebugcoinscachelimit=%d" % CACHE_LIMIT,
        ])
        node = self.nodes[0]
        node.loadwallet("w0")
        node.syncwithvalidationinterfacequeue()
        assert_equal(node.omni_getinfo()["block"], node.getblockcount())
        # Catch-up of the flushed tip is not a strict ancestor of that tip, so
        # this restart must not trim either.
        assert_equal(self.trim_count(node), bounded_trims)
        assert_equal(node.omni_gettransaction(tx_late)["valid"], True)
        holder_after = node.omni_getbalance(holder, 1)["balance"]
        recv_cross_after = node.omni_getbalance(recv_cross, 1)["balance"]
        recv_same_after = node.omni_getbalance(recv_same, 1)["balance"]
        caught_up = node.omni_getcurrentconsensushash()
        assert_equal(node.getindexinfo(), {})

        # The same chain replayed without the tiny bound must agree.
        self.restart_node(0, extra_args=[
            "-omniactivationallowsender=any",
            "-startclean",
        ])
        node = self.nodes[0]
        node.loadwallet("w0")
        reference = node.omni_getcurrentconsensushash()
        assert_equal(reference["consensushash"], caught_up["consensushash"])
        assert_equal(reference["blockhash"], caught_up["blockhash"])
        assert_equal(node.omni_getbalance(holder, 1)["balance"], holder_after)
        assert_equal(node.omni_getbalance(recv_cross, 1)["balance"], recv_cross_after)
        assert_equal(node.omni_getbalance(recv_same, 1)["balance"], recv_same_after)
        assert_equal(node.omni_gettransaction(tx_late)["valid"], True)
        assert_equal(late_block, node.getblockhash(skip_height))

        self.log.info("Reorg after a flushed spend must not evict the restored plain output")
        # 21836f88 trimmed whenever the parsed block was a strict ancestor of
        # coinsDB.GetBestBlock(), including an orphaned flushed block. That
        # replay emptied the cache and unbound decode of the restored output
        # failed. The snapshot best block must be active, so this replay must
        # not trim and the restored output must still decode.
        self.connect_nodes(0, 1)
        self.sync_all()
        self.restart_node(0, extra_args=[
            "-omniactivationallowsender=any",
            "-omnidebugcoinscachelimit=%d" % CACHE_LIMIT,
        ])
        node = self.nodes[0]
        peer = self.nodes[1]
        node.loadwallet("w0")
        if "w1" not in peer.listwallets():
            peer.createwallet(wallet_name="w1", descriptors=True)
        self.connect_nodes(0, 1)
        self.sync_all()
        node.syncwithvalidationinterfacequeue()
        node.sendtoaddress(holder, 1.75)
        self.mine(node, 1, miner)
        self.sync_all()
        node.syncwithvalidationinterfacequeue()
        plain_reorg = self.find_unspent(node, holder, 1.75)
        assert plain_reorg is not None
        # Leave the peer on the chain where the plain output is still unspent.
        self.disconnect_nodes(0, 1)
        spend_raw = node.createrawtransaction(
            [{"txid": plain_reorg["txid"], "vout": plain_reorg["vout"]}],
            {miner: float(plain_reorg["amount"]) - 0.0001},
        )
        spend_signed = node.signrawtransactionwithwallet(spend_raw)
        assert_equal(spend_signed["complete"], True)
        node.sendrawtransaction(spend_signed["hex"])
        spent_block = node.generatetoaddress(1, miner, invalid_call=False)[0]
        node.syncwithvalidationinterfacequeue()
        assert self.find_unspent(node, holder, 1.75) is None
        # Shutdown flushes coinsDB at the spending tip, which erases the output.
        self.restart_node(0, extra_args=[
            "-omniactivationallowsender=any",
            "-omnidebugcoinscachelimit=%d" % CACHE_LIMIT,
        ])
        node = self.nodes[0]
        node.loadwallet("w0")
        node.syncwithvalidationinterfacequeue()
        reorg_trims = self.trim_count(node)
        peer_miner = peer.getnewaddress(address_type="legacy")
        peer.generatetoaddress(2, peer_miner, invalid_call=False)
        self.connect_nodes(0, 1)
        # The orphaned plain spend returns to node 0's mempool and is absent
        # on the peer, so sync blocks only.
        self.sync_blocks()
        node.syncwithvalidationinterfacequeue()
        assert node.getbestblockhash() != spent_block
        assert_equal(node.getbestblockhash(), peer.getbestblockhash())
        # The flushed spending block is orphaned. Under 21836f88 every common
        # ancestor was still a strict ancestor of that flushed block, so the
        # limit-0 replay trimmed the restored output out of the cache.
        assert_equal(node.getblock(spent_block)["confirmations"], -1)
        # The orphaned plain spend is back in the mempool, so listunspent hides
        # the restored output. The chainstate coin itself must still be unspent.
        chain_coin = node.gettxout(plain_reorg["txid"], plain_reorg["vout"], False)
        assert chain_coin is not None
        restored = {
            "txid": plain_reorg["txid"],
            "vout": plain_reorg["vout"],
            "scriptPubKey": chain_coin["scriptPubKey"]["hex"],
            "amount": chain_coin["value"],
        }
        # Replace the orphaned plain spend so the Omni transaction can enter
        # the mempool. A higher fee is required for BIP125 replacement.
        pending_reorg = self.spend_amount(node, restored, recv_cross, holder, "1", "0.0005")
        pending_reorg_raw = node.getrawtransaction(pending_reorg)
        assert_equal(node.omni_gettransaction(pending_reorg)["txid"], pending_reorg)
        assert_equal(node.omni_getpayload(pending_reorg)["payload"], node.omni_createpayload_simplesend(1, "1"))
        assert_equal(node.omni_decodetransaction(pending_reorg_raw)["txid"], pending_reorg)
        pending_ids = [entry["txid"] for entry in node.omni_listpendingtransactions()]
        assert pending_reorg in pending_ids
        # The rewind replay must not trim: the flushed best block is orphaned,
        # and the disconnect marked the cache inconsistent with the snapshot.
        assert_equal(self.trim_count(node), reorg_trims)
        self.mine(node, 1, miner)
        node.syncwithvalidationinterfacequeue()
        assert_equal(node.omni_gettransaction(pending_reorg)["valid"], True)
        assert_equal(node.getindexinfo(), {})


if __name__ == "__main__":
    OmniCoinsCacheBoundTest().main()

