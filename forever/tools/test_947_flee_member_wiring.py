"""#947 pinned where the glue lives (a host file with a Player cannot be a standalone test).

Maraudon step 13: a hit healer ran 27 yd to a spot 16.6 yd from a skipped pack, inside its wake range, and the pack joined the fight. The
run's pull hold also let the healer go while the tank was still walking in, and the freed healer trailed the tank off the stand.

(a) The pull healer's hold is let go for reach or sight only once the tank is in combat (DungeonRun::PullHoldHealerKeep).
(b) MovementAction::Flee does not send a hit bot to a group member whose spot wakes an unpulled pack (IdleMobVeto::Wakes), the same veto
    the step-away and the lead-trail flee use; the flee then goes on to the step-away.
The kill-target half of the issue is #954 (PackSafeKillPolicy); this change does not touch it.
"""
import pathlib
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
ORDERS = (ROOT / "forever/src/host/TbOrders.cpp").read_text()
POLICY = (ROOT / "runtime/DungeonRunPolicy.h").read_text()
MOVEMENT = (ROOT / "ai/playerbot/strategy/actions/MovementActions.cpp").read_text()


def body(text, start, end):
    i = text.index(start)
    return text[i:text.index(end, i + len(start))]


class Flee947WiringTest(unittest.TestCase):
    def test_held_healer_is_kept_until_the_tank_fights(self):
        supervise = body(ORDERS, "void SuperviseRunPullHealer(Player* bot, PlayerbotAI* ai)", "\n}\n")
        self.assertIn("DungeonRun::PullHoldHealerKeep(yd, sight, tank->IsInCombat())", supervise)
        self.assertNotIn("PullHoldHealerStillHeld(", supervise)
        keep = body(POLICY, "inline bool PullHoldHealerKeep(", "\n}\n")
        self.assertIn("!tankInCombat ||", keep)

    def test_flee_to_a_member_refuses_a_spot_that_wakes_a_pack(self):
        flee = body(MOVEMENT, "bool MovementAction::Flee(Unit *target)", "// Back off the way the group came")
        veto = flee.index("memberVeto.Wakes(fleeTarget->GetPositionX(), fleeTarget->GetPositionY())")
        near = flee.index("succeeded = MoveNear(fleeTarget);")
        self.assertLess(veto, near)
        self.assertIn("fleeTarget = nullptr;", flee[veto:near])
        self.assertIn("instanceMap->IsDungeon()", flee[:near])


if __name__ == "__main__":
    unittest.main()
