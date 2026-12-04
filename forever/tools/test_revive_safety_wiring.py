#!/usr/bin/env python3
"""Wiring checks for reviving away from the camp that killed the bot.

The corpse-revive safety count uses a hostile creature's aggro radius, not
melee range, so a ghost does not revive inside a pack; and a free pool bot
under resurrection sickness starts no new fight.

Run:
  python3 forever/tools/test_revive_safety_wiring.py
  python3 forever/tools/test_revive_safety_wiring.py --mutate   # must FAIL
"""
import pathlib
import sys
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
MUTATE = False


def read(rel):
    text = (ROOT / rel).read_text(encoding="utf-8")
    if MUTATE:
        text = text.replace("creature->GetAttackDistance(bot)", "creature->GetMeleeRange(bot)")
        text = text.replace("if (FindReviveEscapePoint(ai, bot, escapeX, escapeY, escapeZ))", "if (false)")
    return text


class TestReviveSafety(unittest.TestCase):
    def test_aggro_count_uses_aggro_radius(self):
        src = read("ai/playerbot/WorldPosition.cpp")
        body = src[src.index("uint32 WorldPosition::getUnitsAggro"):]
        body = body[:body.index("return count;")]
        self.assertIn("creature->HasReactState(REACT_AGGRESSIVE) && creature->IsHostileTo(bot)", body)
        self.assertIn("creature->GetAttackDistance(bot)", body)

    def test_sick_free_bot_starts_no_fight(self):
        src = read("ai/playerbot/strategy/actions/ChooseTargetActions.cpp")
        revenge = src.index("if (isRevenge)")
        sick = src.index("bot->HasAura(SPELL_ID_PASSIVE_RESURRECTION_SICKNESS) && sRandomBotFacade.IsFreeBot(bot)")
        self.assertLess(revenge, sick)

    def test_healer_revive_takes_sickness_off_a_bot(self):
        for rel in ("ai/playerbot/strategy/actions/ReviveFromCorpseAction.cpp", "forever/src/host/TbPoolHelpers.h"):
            src = read(rel)
            self.assertIn('GetBoolDefault("TortoiseBots.World.BotResurrectionSickness", false)', src)
            self.assertIn("bot->RemoveAurasDueToSpell(SPELL_ID_PASSIVE_RESURRECTION_SICKNESS)", src)

    def test_revive_inside_a_camp_moves_the_bot_out(self):
        # A healer or corpse can revive inside a hostile camp (graveyards with
        # mobs on the safe loc). Both revive paths must walk the fresh bot out
        # before normal AI parks it there again.
        src = read("ai/playerbot/strategy/actions/ReviveFromCorpseAction.cpp")
        self.assertEqual(
            2, src.count("if (FindReviveEscapePoint(ai, bot, escapeX, escapeY, escapeZ))"))
        self.assertEqual(2, src.count('logEvent(ai, "ReviveEscape"'))
        self.assertEqual(2, src.count('"move_revive_escape"'))

        helper = src[src.index("bool FindReviveEscapePoint"):]
        helper = helper[:helper.index("\n    }")]
        self.assertIn("TortoiseBots::ShouldEscapeReviveSpot(aggro)", helper)
        self.assertIn("FleeManager", helper)
        self.assertIn("TortoiseBots::kReviveEscapeYd", helper)

        # Both call sites sit after the resurrection that makes the bot alive.
        healer = src.index("ActivateSpiritHealer(bot, spiritHealer)")
        corpse = src.index("session->HandleReclaimCorpse(packet)")
        first = src.index("if (FindReviveEscapePoint(ai, bot, escapeX, escapeY, escapeZ))")
        second = src.index("if (FindReviveEscapePoint(ai, bot, escapeX, escapeY, escapeZ))", first + 1)
        self.assertGreater(first, corpse)
        self.assertGreater(second, healer)


if __name__ == "__main__":
    if "--mutate" in sys.argv:
        MUTATE = True
        sys.argv.remove("--mutate")
    unittest.main()
