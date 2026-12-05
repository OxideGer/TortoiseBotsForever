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
        text = text.replace(", false, false, false, true, \"move_revive_escape\")",
                            ", false, false, false, false, \"move_revive_escape\")")
        text = text.replace("TortoiseBots::ReviveSpotScanTrusted(inSight, gridLoaded)", "true")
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

    def test_escape_walk_ignores_hostiles_and_logs_result(self):
        # The hostiles stand on the revive point: the enemy clip would cut the
        # escape route at its first point and nothing would move. The escape is
        # the one move that walks through them, and it logs where and whether it
        # actually dispatched (the round-7 rows fired without any displacement).
        src = read("ai/playerbot/strategy/actions/ReviveFromCorpseAction.cpp")
        self.assertEqual(
            2, src.count(', false, false, false, true, "move_revive_escape")'))
        self.assertEqual(2, src.count('escaped ? "moving" : "refused"'))
        self.assertEqual(
            2, src.count('sPlayerbotAIConfig.logEvent(ai, "ReviveEscape", "corpse", escapeInfo,') +
               src.count('sPlayerbotAIConfig.logEvent(ai, "ReviveEscape", "healer", escapeInfo,'))
        # A refusal logs the map and the MoveTo failure site, so the next round
        # can tell a bad destination from a clipped route.
        self.assertEqual(2, src.count('ai::MoveFailReasonName(AI_VALUE(LastMovement&, "last movement").moveFailReason)'))
        self.assertIn("revive escape (corpse) to", src)
        self.assertIn("revive escape (healer) to", src)

    def test_hostile_graveyard_is_not_used_for_a_healer_revive(self):
        src = read("ai/playerbot/strategy/actions/ReviveFromCorpseAction.cpp")
        # The policy decides between a quiet body, the next quiet yard and
        # reviving where it is; the healer path applies it after picking a yard.
        self.assertIn("TortoiseBots::ChooseGraveyardRevive", src)
        self.assertIn("TortoiseBots::kNextGraveyardSearchYd", src)
        self.assertIn("GetWorldSafeLocs()", src)
        self.assertIn("ClosestGraveyardSafe(bot,", src)
        self.assertIn("GetUnitsAggro(units, bot)", src)
        self.assertIn('logEvent(ai, "ReviveGraveyardAvoided"', src)
        # A yard is only judged quiet when it could be surveyed: the bounded
        # grid query reads an unloaded grid as empty (Flame Crest's four
        # soldiers on the healer read quiet for every round-11 revive).
        self.assertIn("TortoiseBots::ReviveSpotScanTrusted(inSight, gridLoaded)", src)
        self.assertIn("IsGridLoaded(point.getX(), point.getY())", src)
        pick = src.index('AI_VALUE(GuidPosition, "best graveyard")')
        resolve = src.index("ResolveHealerGraveyard(ai, bot, corpse, graveEntry, grave)")
        healer = src.index("if (grave && grave.fDist(bot) < sPlayerbotAIConfig.sightDistance)")
        self.assertGreater(resolve, pick)
        self.assertLess(resolve, healer)
        # The choice belongs to one death and is cleared by every revival path.
        self.assertGreaterEqual(src.count("ai->ClearReviveGraveChoice();"), 2)
        self.assertIn("reviveGraveDecidedGhostTime_", src)

    def test_graveyard_choice_state_is_per_death(self):
        src = read("ai/playerbot/PlayerbotAI.h")
        self.assertIn("reviveGraveSafeLocId_", src)
        self.assertIn("reviveGraveDecidedGhostTime_", src)
        self.assertIn("reviveGraveCorpseRun_", src)
        self.assertIn("ClearReviveGraveChoice", src)


if __name__ == "__main__":
    if "--mutate" in sys.argv:
        MUTATE = True
        sys.argv.remove("--mutate")
    unittest.main()
