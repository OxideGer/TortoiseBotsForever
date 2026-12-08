#!/usr/bin/env python3
"""Wiring test: the paladin protection action casts Blessing of Protection, not a non-Forever name.

"hand of protection" has no spell on Forever, so the action never resolved and Blessing of Protection was never cast
(issue #1065). This pins the action name, the victim-escape word, the spell-id row and the absence of the old name.
"""
import csv
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
PALADIN_ACTIONS = (ROOT / "ai/playerbot/strategy/paladin/PaladinActions.h").read_text(encoding="utf-8")
VICTIM_ESCAPE = (ROOT / "ai/playerbot/VictimEscapePolicy.h").read_text(encoding="utf-8")
SPELL_IDS = ROOT / "forever/data/waterys/forever-spell-ids.csv"
OLD_NAME = "hand of protection"
NEW_NAME = "blessing of protection"
BOP_IDS = {"1022", "5599", "10278"}


def paladin_row(name):
    with SPELL_IDS.open(encoding="utf-8", newline="") as fh:
        for row in csv.DictReader(fh):
            if row["class"] == "paladin" and row["tb_spell_name"] == name:
                return row
    return None


class BlessingOfProtectionWiringTest(unittest.TestCase):
    def test_paladin_action_uses_forever_name(self):
        match = re.search(r'CastBlessingOfProtectionOnPartyAction\(PlayerbotAI\* ai\) : CastProtectSpellAction\(ai, "([^"]+)"\)',
                          PALADIN_ACTIONS)
        self.assertIsNotNone(match, "CastBlessingOfProtectionOnPartyAction no longer passes a spell name")
        self.assertEqual(match.group(1), NEW_NAME)

    def test_target_is_one_shared_value(self):
        # #1082: the action, the reach step and the trigger all read the one "blessing of protection target" value.
        self.assertIn('virtual std::string GetTargetName() override { return "blessing of protection target"; }', PALADIN_ACTIONS)
        bop = PALADIN_ACTIONS[PALADIN_ACTIONS.index("class CastBlessingOfProtectionOnPartyAction"):PALADIN_ACTIONS.index("class UpdatePaladinPveStrategiesAction")]
        self.assertNotIn("GetTarget() override", bop)         # the target comes from the value, not a local pick
        self.assertIn("creators[\"blessing of protection target\"]", (ROOT / "ai/playerbot/strategy/values/ValueContext.h").read_text(encoding="utf-8"))
        self.assertIn("BlessingOfProtectionTargetTrigger", (ROOT / "ai/playerbot/strategy/triggers/TriggerContext.h").read_text(encoding="utf-8"))

    def test_value_rule(self):
        value = (ROOT / "ai/playerbot/strategy/values/PartyMemberToHeal.cpp").read_text(encoding="utf-8")
        start = value.index("Unit* BlessingOfProtectionTarget::Calculate()")
        body = value[start:value.index("Unit* PartyMemberToProtect::Calculate()")]
        self.assertIn("MEMBER_FLAG_MAINTANK", body)          # the raid main tank is a tank whatever its spec
        self.assertIn("MEMBER_FLAG_MAINASSIST", body)
        self.assertIn("ai->IsTank((Player*)victim)", body)
        self.assertIn('ai->HasAura("forbearance", victim)', body)
        self.assertIn("PickBopTarget(candidates)", body)
        self.assertNotIn("pVictim == bot", body)              # the caster is a candidate

    def test_paladin_rows_use_the_bop_trigger(self):
        for rel in ("ai/playerbot/strategy/paladin/GenericPaladinStrategy.cpp",
                    "ai/playerbot/strategy/paladin/PaladinStrategy.cpp",
                    "ai/playerbot/strategy/paladin/HolyPaladinStrategy.cpp"):
            text = (ROOT / rel).read_text(encoding="utf-8")
            self.assertIn('"blessing of protection target"', text, rel)
            self.assertNotIn('"protect party member"', text, rel)

    def test_victim_escape_word_uses_forever_name(self):
        self.assertIn('case VictimEscape::AskProtection: return "%s";' % NEW_NAME, VICTIM_ESCAPE)

    def test_old_name_is_gone_from_code(self):
        for path in (ROOT / "ai/playerbot/strategy/paladin/PaladinActions.h", ROOT / "ai/playerbot/VictimEscapePolicy.h"):
            self.assertNotIn(OLD_NAME, path.read_text(encoding="utf-8").lower(), path.name)

    def test_spell_id_row_points_at_blessing_of_protection(self):
        row = paladin_row(NEW_NAME)
        self.assertIsNotNone(row, "no paladin row for %s" % NEW_NAME)
        self.assertEqual(row["status"], "OK")
        self.assertEqual(row["forever_rank1_id"], "1022")
        self.assertEqual(set(row["forever_all_rank_ids"].split(";")), BOP_IDS)

    def test_old_name_row_is_gone(self):
        self.assertIsNone(paladin_row(OLD_NAME))
        with SPELL_IDS.open(encoding="utf-8", newline="") as fh:
            for row in csv.DictReader(fh):
                if row["class"] == "paladin":
                    self.assertNotEqual(row["forever_rank1_id"], "66", row["tb_spell_name"])


if __name__ == "__main__":
    unittest.main()
