"""Wiring pin for the quest scope rule (#1073).

Pickup and travel must agree on which quests bots may work: Expansion 0, Expansion -2 minus the deny list, or a
Forever custom re-ID (91xxx / 99xxx). The pickup gate calls the shared policy with the quest's title; both travel
files call the same helper instead of comparing `GetExpansion() != 0` themselves.

Run: python3 -m unittest forever/tools/test_quest_scope_wiring.py
"""
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent


class QuestScopeWiring(unittest.TestCase):
    def test_travel_files_no_longer_compare_expansion_directly(self):
        for rel in ("forever/src/host/TbTravelHelpers.cpp", "forever/src/host/travel/TbTravelCore.cpp"):
            text = (ROOT / rel).read_text()
            self.assertNotIn("GetExpansion() != 0", text, rel)

    def test_travel_files_use_the_shared_scope_helper(self):
        for rel in ("forever/src/host/TbTravelHelpers.cpp", "forever/src/host/travel/TbTravelCore.cpp"):
            text = (ROOT / rel).read_text()
            self.assertIn("QuestInBotScope", text, rel)

    def test_pickup_gate_passes_the_quest_title(self):
        text = (ROOT / "forever/src/host/TbQuestHelpers.h").read_text()
        self.assertIn(
            "IsVanillaOrCustomQuest(questId, quest->GetExpansion(), hasGiver, hasEnder, quest->GetLogTitle())",
            text,
        )

    def test_policy_exposes_the_shared_scope_helper(self):
        text = (ROOT / "ai/playerbot/policy/quest/QuestFilterPolicy.h").read_text()
        self.assertIn("bool QuestInBotScope(", text)
        self.assertIn("bool IsDeniedForeverQuest(", text)


if __name__ == "__main__":
    unittest.main()
