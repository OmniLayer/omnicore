#!/usr/bin/env python3
# Copyright (c) 2026 The Omni Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Class B and padded Class C freeze/unfreeze use the payload address."""

from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import assert_equal


class OmniFreezeClassB(BitcoinTestFramework):
    def set_test_params(self):
        self.num_nodes = 1
        self.setup_clean_chain = True

    def skip_test_if_missing_module(self):
        self.skip_if_no_wallet()

    def build_class_b(self, node, from_addr, payload_hex):
        utxos = node.listunspent(1, 9999999, [from_addr])
        assert utxos
        utxo = max(utxos, key=lambda u: u["amount"])
        pubkey = node.getaddressinfo(from_addr)["pubkey"]
        raw = node.omni_createrawtx_input("", utxo["txid"], utxo["vout"])
        raw = node.omni_createrawtx_multisig(raw, payload_hex, from_addr, pubkey)
        prevtxs = [{
            "txid": utxo["txid"],
            "vout": utxo["vout"],
            "scriptPubKey": utxo["scriptPubKey"],
            "value": utxo["amount"],
        }]
        raw = node.omni_createrawtx_change(raw, prevtxs, from_addr, 0.0001)
        signed = node.signrawtransactionwithwallet(raw)
        assert signed["complete"]
        return signed["hex"]

    def issue_freezable(self, node, issuer, holder, miner, name):
        issuance = node.omni_sendissuancemanaged(
            issuer, 1, 2, 0, "Test", "Freeze", name, "", ""
        )
        self.generatetoaddress(node, 1, miner)
        prop = node.omni_gettransaction(issuance)["propertyid"]
        node.omni_sendgrant(issuer, holder, prop, "1000")
        self.generatetoaddress(node, 1, miner)
        node.omni_sendenablefreezing(issuer, prop)
        self.generatetoaddress(node, 11, miner)
        return prop

    def run_test(self):
        node = self.nodes[0]
        miner = node.getnewaddress("", "legacy")
        issuer = node.getnewaddress("", "legacy")
        holder = node.getnewaddress("", "legacy")
        receiver = node.getnewaddress("", "legacy")

        self.generatetoaddress(node, 120, miner)
        node.sendmany("", {issuer: 8, holder: 5, receiver: 2})
        node.sendtoaddress("moneyqMan7uh8FqdCA2BV5yZ8qVrc9ikLP", 0.1)
        self.generatetoaddress(node, 1, miner)

        prop = self.issue_freezable(node, issuer, holder, miner, "CLASSB")
        payload = node.omni_createpayload_freeze(holder, prop, "1")
        assert_equal(len(payload), 74)
        txid = node.sendrawtransaction(self.build_class_b(node, issuer, payload))
        self.generatetoaddress(node, 1, miner)

        freeze = node.omni_gettransaction(txid)
        assert_equal(freeze["valid"], True)
        assert_equal(node.omni_getbalance(holder, prop)["frozen"], "1000.00000000")
        assert_equal(node.omni_getbalance(issuer, prop)["frozen"], "0.00000000")

        spend = node.omni_send(holder, receiver, prop, "1")
        self.generatetoaddress(node, 1, miner)
        assert_equal(node.omni_gettransaction(spend)["valid"], False)
        assert_equal(node.omni_getbalance(receiver, prop)["balance"], "0.00000000")

        unfreeze_payload = node.omni_createpayload_unfreeze(holder, prop, "1")
        unfreeze = node.sendrawtransaction(
            self.build_class_b(node, issuer, unfreeze_payload)
        )
        self.generatetoaddress(node, 1, miner)
        assert_equal(node.omni_gettransaction(unfreeze)["valid"], True)
        assert_equal(node.omni_getbalance(holder, prop)["frozen"], "0.00000000")

        spend_ok = node.omni_send(holder, receiver, prop, "1")
        self.generatetoaddress(node, 1, miner)
        assert_equal(node.omni_gettransaction(spend_ok)["valid"], True)
        assert_equal(node.omni_getbalance(receiver, prop)["balance"], "1.00000000")

        prop2 = self.issue_freezable(node, issuer, holder, miner, "PADDED")
        padded = node.omni_createpayload_freeze(holder, prop2, "1") + "00"
        assert_equal(len(padded), 76)
        padded_txid = node.omni_sendrawtx(issuer, padded)
        self.generatetoaddress(node, 1, miner)
        assert_equal(node.omni_gettransaction(padded_txid)["valid"], True)
        assert_equal(node.omni_getbalance(holder, prop2)["frozen"], "1000.00000000")
        assert_equal(node.omni_getbalance(issuer, prop2)["frozen"], "0.00000000")


if __name__ == "__main__":
    OmniFreezeClassB().main()
