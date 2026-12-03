#!/usr/bin/env python3
"""Wiring pins for #807 review round 1: bag cleanup protection and between-runs vendor step."""
import pathlib
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]


def read(rel):
    return (ROOT / rel).read_text(encoding="utf-8")


LOOT_ROLL = read("ai/playerbot/strategy/actions/LootRollAction.cpp")
LOOT_ROLL_POLICY = read("ai/playerbot/policy/loot/LootRollPolicy.h")
SELL_CPP = read("ai/playerbot/strategy/actions/SellAction.cpp")
SELL_H = read("ai/playerbot/strategy/actions/SellAction.h")
VENDOR_POLICY = read("ai/playerbot/policy/gear/BetweenRunsVendorPolicy.h")
TRIGGERS_H = read("ai/playerbot/strategy/triggers/GenericTriggers.h")
TRIGGERS_CPP = read("ai/playerbot/strategy/triggers/GenericTriggers.cpp")
MAINTENANCE = read("ai/playerbot/strategy/generic/MaintenanceStrategy.cpp")
TRIGGER_CTX = read("ai/playerbot/strategy/triggers/TriggerContext.h")
SLICE_CTX = read("forever/src/slice/SliceAiObjectContext.cpp")
SLICE_GEN = read("forever/tools/slice_gen_context.py")
TB_RUN = read("forever/src/host/run/TbRun.cpp")


class BagCleanupAndVendorWiring(unittest.TestCase):
    def test_loot_relief_protects_soulbound_equippable_and_used_white_items(self):
        self.assertIn("c.isSoulbound = item->IsSoulBound();", LOOT_ROLL)
        self.assertIn("c.isEquippable =", LOOT_ROLL)
        self.assertIn("ITEM_CLASS_ARMOR", LOOT_ROLL)
        self.assertIn("ITEM_CLASS_WEAPON", LOOT_ROLL)
        self.assertIn("IsUsedByBotProfessionsOrClass(ai, bot, proto)", LOOT_ROLL)
        self.assertIn("if (itemProto->GetQuality() > ITEM_QUALITY_NORMAL || item->IsSoulBound())", LOOT_ROLL)
        self.assertIn("if (c.quality > 1 || c.isSoulbound || c.isNoUserDestroy)", LOOT_ROLL_POLICY)
        self.assertIn("if (c.quality >= 1 && (c.isEquippable || c.isNonTrashWhite))", LOOT_ROLL_POLICY)

    def test_between_runs_vendor_step_reuses_sell_action_and_maintenance(self):
        self.assertIn("ShouldVendorBetweenRuns(", VENDOR_POLICY)
        self.assertIn("IsBetweenRunsVendorItem(", VENDOR_POLICY)
        self.assertIn("kBetweenRunsVendorFreeSlotsFloor = 12", VENDOR_POLICY)
        self.assertIn("BetweenRunsVendorStock(", SELL_H)
        self.assertIn("BetweenRunsVendorReady(", SELL_H)
        self.assertIn("SellBetweenRuns(", SELL_H)
        self.assertIn('if (event.getSource() == "vendor between runs")', SELL_CPP)
        self.assertIn("VendorSaleStock(ai, true)", SELL_CPP)
        self.assertIn("ai::FreePlainBagSlots(bot)", SELL_CPP)
        self.assertIn("ai::FreePlainBagSlots(bot)", TB_RUN)
        self.assertIn("kStartFreeSlots == ai::kBetweenRunsVendorFreeSlotsFloor", TB_RUN)
        self.assertIn("class VendorBetweenRunsTrigger", TRIGGERS_H)
        self.assertIn("SellAction::BetweenRunsVendorReady(ai)", TRIGGERS_CPP)
        self.assertIn('"vendor between runs"', MAINTENANCE)
        self.assertIn('new NextAction("sell"', MAINTENANCE)
        self.assertIn('creators["vendor between runs"]', TRIGGER_CTX)
        self.assertIn('creators["vendor between runs"]', SLICE_CTX)
        self.assertIn("vendor between runs", SLICE_GEN)


if __name__ == "__main__":
    unittest.main()
