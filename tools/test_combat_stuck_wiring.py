"""The combat-stuck give-up's two homes.

The decision is pure (ai/playerbot/policy/combat/CombatStuckPolicy.h, tools/test_combat_stuck_policy.cpp). This pins where
it runs: the unstuck action keeps the original five-minute path, and the trigger decides the no-damage window itself,
because triggers are polled whether or not their action wins the engine's relevance race - a wedged reach is pushed above
its own cast and owns every tick, so the unstuck action alone could never end that stand-off (2026-12-03: a priest stood
in melee with three attackers for 39 minutes).
"""
import pathlib
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]
TRIGGERS = (ROOT / "ai/playerbot/strategy/triggers/StuckTriggers.h").read_text()
UNSTUCK = (ROOT / "ai/playerbot/strategy/actions/UnstuckAction.cpp").read_text()
GIVEUP = (ROOT / "ai/playerbot/strategy/actions/CombatStuckGiveUp.h").read_text()
POLICY = (ROOT / "ai/playerbot/policy/combat/CombatStuckPolicy.h").read_text()


class CombatStuckGiveUpWiring(unittest.TestCase):
    def test_the_give_up_has_one_implementation(self):
        self.assertIn("bool GiveUpCombatStuckTarget(PlayerbotAI* ai, Player* bot, std::string const& extra", GIVEUP)
        self.assertIn("bool ai::GiveUpCombatStuckTarget(", UNSTUCK)
        self.assertEqual(UNSTUCK.count("GiveUpCombatStuckTarget(ai, bot"), 1)   # the action's own call
        self.assertNotIn("static void GiveUpCombatStuckTarget", UNSTUCK)

    def test_the_trigger_decides_the_no_damage_window(self):
        self.assertIn('#include "playerbot/strategy/actions/CombatStuckGiveUp.h"', TRIGGERS)
        self.assertIn('creators["combat stuck"]', (ROOT / "forever/src/slice/SliceAiObjectContext.cpp").read_text())
        self.assertIn("CombatStuckNoDamageElapsed(", TRIGGERS)
        self.assertIn("GiveUpCombatStuckTarget(ai, bot, \"|nodmg=\"", TRIGGERS)
        self.assertIn("COMBAT_STUCK_NO_DAMAGE_MS", POLICY)
        # The clock is the trigger's own: Reset() clears the engine's combat start stamp mid-fight.
        self.assertIn('"combat no damage since"', TRIGGERS)
        self.assertIn('"combat no damage target"', TRIGGERS)


if __name__ == "__main__":
    unittest.main()
