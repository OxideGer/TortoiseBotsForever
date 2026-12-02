#!/usr/bin/env python3
"""Behaviour and wiring checks for the guild-order need list (#610).

The store helpers AddNeedItem/SetNeedItems/ReplaceNeedItems/ClearNeedItems and
the tick's shrink/resume pass are host code, but their rules live in
runtime/GuildOrderNeedPolicy.h: merge a missing material, whisper the giver
once per new fact, shrink as bags/mail/bank deliveries arrive, resume when the
list empties. This compiles and runs forever/tools/test_guild_order_need_policy.cpp
and then pins the wiring the pure test cannot see.

Run:
  python3 -m unittest forever/tools/test_guild_order_need_wiring.py
"""
import pathlib
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
PURE_TEST = ROOT / "forever/tools/test_guild_order_need_policy.cpp"
HOST_HEADER = ROOT / "forever/src/host/TbHostGuildOrders.h"
HOST_CPP = ROOT / "forever/src/host/TbHostGuildOrders.cpp"
ENCHANT_CPP = ROOT / "forever/src/host/TbHostGuildOrderEnchant.cpp"
CATALOG = ROOT / "forever/src/host/TbTextCatalog.h"
ADDON = ROOT / "forever/src/host/TbAddonOrders.cpp"
PLAY_DOC = ROOT / "docs/play/guild-orders.md"
DEV_DOC = ROOT / "docs/developers/guild-supply.md"


def read(path):
    return path.read_text(encoding="utf-8")


def run_pure_test():
    if shutil.which("g++") is None:
        raise unittest.SkipTest("no g++")
    build = pathlib.Path(tempfile.mkdtemp(prefix="guild-order-need-"))
    command = ["g++", "-std=c++17", "-O1", "-Wall", "-Wextra", "-I", str(ROOT)]
    command += [str(PURE_TEST), "-o", str(build / "test_guild_order_need_policy")]
    built = subprocess.run(command, capture_output=True, text=True, timeout=180)
    if built.returncode != 0:
        raise AssertionError("compile failed:\n" + built.stdout + built.stderr)
    ran = subprocess.run([str(build / "test_guild_order_need_policy")],
                         capture_output=True, text=True, timeout=120)
    if ran.returncode != 0 or "PASS: test_guild_order_need_policy" not in ran.stdout:
        raise AssertionError("the need policy test failed:\n" + ran.stdout + ran.stderr)


class TestGuildOrderNeedList(unittest.TestCase):
    def test_pure_policy(self):
        run_pure_test()

    def test_store_helpers_declared_and_defined(self):
        header = read(HOST_HEADER)
        source = read(HOST_CPP)
        for declaration in (
            "void AddNeedItem(",
            "void SetNeedItems(",
            "bool ReplaceNeedItems(",
            "void ClearNeedItems(",
            "void FlushNeedWhisper(",
        ):
            self.assertIn(declaration, header, declaration)
        for definition in (
            "void AddNeedItem(uint32_t botGuidLow, uint32_t itemId, uint32_t count, bool bankDenied)",
            "void SetNeedItems(uint32_t botGuidLow, std::vector<NeedItem> const& items, bool bankDenied)",
            "bool ReplaceNeedItems(uint32_t botGuidLow, std::vector<NeedItem> const& expected,",
            "void ClearNeedItems(uint32_t botGuidLow)",
            "void FlushNeedWhisper(uint32_t botGuidLow)",
        ):
            self.assertIn(definition, source, definition)

    def test_unsourceable_reagent_joins_list_without_parking(self):
        source = read(HOST_CPP)
        self.assertIn("SetNeedItems(botGuidLow, list, bankDenied);", source)
        self.assertIn("AddNeedItem(botGuidLow, need.itemId, need.count, bankDenied);", source)
        self.assertIn('outReason = "needitems";', source)
        self.assertIn("MergeNeedItem(list, need.itemId, need.count);", source)
        # A no-source step parks the row instead of ending it cant.
        self.assertIn("MergeNeedItem(list, rec.itemId, dec.remaining);", source)
        self.assertIn('"[W9] need id=', source)

    def test_tick_shrinks_and_resumes(self):
        source = read(HOST_CPP)
        self.assertIn("CollectNeedHeld(bot, record, held);", source)
        self.assertIn("ShrinkNeedItems(record.needItems, held);", source)
        self.assertIn("NeedListResumes(parked, record.needItems)", source)
        self.assertIn("NeedLadderCheckDue(nowMs, record.lastBankCheckMs)", source)
        self.assertIn("!MaintainNeedItems(bot, rec, uint32_t(nowMs))", source)
        self.assertIn("town::GetMailItem(bot, itemGuid)", source)
        self.assertIn("guild::BankItemCount(record.guildId, need.itemId)", source)

    def test_whisper_once_per_change(self):
        source = read(HOST_CPP)
        self.assertIn("NeedWhisperDue(record->state, record->reason", source)
        self.assertIn("NeedListNeedsWhisper(record->lastNeedWhisper", source)
        self.assertIn("NeedWhisperTokenUnion(record->lastNeedWhisper, record->needItems)", source)
        self.assertIn('"tb_guildorder_need"', source)
        self.assertIn("tb_guildorder_need", read(CATALOG))
        # The enchant leg shares the same list and the same whisper gate.
        enchant = read(ENCHANT_CPP)
        self.assertIn("record.needWhispered = !NeedListNeedsWhisper(", enchant)
        self.assertIn("FlushNeedWhisper(botGuidLow);", enchant)

    def test_rows_and_docs(self):
        self.assertIn("NeedItemsToken(order.needItems)", read(ADDON))
        play = read(PLAY_DOC)
        self.assertIn("need list", play.lower())
        self.assertIn("needitems", play)
        dev = read(DEV_DOC)
        self.assertIn("need list", dev.lower())
        self.assertIn("AddNeedItem", dev)


if __name__ == "__main__":
    unittest.main()
