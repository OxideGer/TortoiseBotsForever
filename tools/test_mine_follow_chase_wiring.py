"""#1116: a live Gnomeregan mine (AvoidAoePolicy.h kProximityMines) holds native follow and the chase fallback like a keep-out row,
and the stand-pull walk is judged by the path the leash's pathfinding walk takes, not only its straight line. The pure rules are in
tools/test_avoid_aoe_policy.cpp; these pins keep the glue the policy cannot see."""
import pathlib
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]
MOVEMENT = (ROOT / "ai/playerbot/strategy/actions/MovementActions.cpp").read_text()
REACH = (ROOT / "ai/playerbot/strategy/actions/ReachTargetActions.cpp").read_text()
KEEPOUT = (ROOT / "ai/playerbot/policy/loot/CreatureAuraKeepoutPolicy.h").read_text()
AVOID = (ROOT / "ai/playerbot/AvoidAoePolicy.h").read_text()


def body(text, start, end="\n}\n"):
    i = text.index(start)
    return text[i:text.index(end, i + len(start))]


class MineFollowChaseWiringTest(unittest.TestCase):
    def test_hold_outside_keepout_uses_the_mine_row(self):
        fn = body(MOVEMENT, "bool MovementAction::HoldOutsideKeepout(")
        self.assertIn("FindProximityMine(unit->GetMapId(), unit->GetEntry())", fn)
        self.assertIn("ProximityMineKeepoutRow(*mine)", fn)
        # Judged on the trigger's own terms, exactly as GenericTriggers.cpp registers the mine's hazard.
        self.assertIn("ProximityMineAvoidedBy(true, sServerFacade.IsAlive(unit), sServerFacade.IsHostileTo(unit, bot),", fn)
        self.assertIn("PlayerbotAI::IsTank(bot), bot->IsInCombat())", fn)
        # The listed rows keep their own gate; the mine row bypasses it and skips the tank-chase test (never tank-exempt).
        applies = fn.index("if (!CreatureAuraKeepoutApplies(true, row, true, true, guid == explicitTarget))")
        tank = fn.index("if (tankChase && CreatureAuraChaseExempt(*row, true))")
        self.assertLess(applies, tank)
        self.assertLess(tank, fn.index("PlanCreatureAuraFollow("))

    def test_chase_hold_does_not_skip_a_mine_map_for_a_tank(self):
        fn = body(MOVEMENT, "bool MovementAction::HoldChaseOutsideKeepout(")
        self.assertIn("!ProximityMineMapListed(bot->GetMapId())", fn)
        self.assertIn("inline bool ProximityMineMapListed", AVOID)

    def test_the_mine_row_is_the_ring_and_never_tank_exempt(self):
        fn = body(KEEPOUT, "inline CreatureAuraKeepout ProximityMineKeepoutRow(", "\n    }\n")
        self.assertIn("ProximityMineRingYd(mine), false }", fn)

    def test_stand_pull_walk_is_judged_by_its_path(self):
        fn = body(REACH, "bool ai::StandPullWalkEntersMineRing(")
        self.assertIn("PathEntersAoeHazard", fn)
        self.assertIn("GetPathTo(WorldPosition(bot->GetMapId(), x, y, z), bot)", fn)
        # The straight-line check stays as the fallback when the path is empty or has fewer than two points.
        self.assertIn("WalkEntersAoeHazard(circle,", fn)
        self.assertIn("inline bool PathEntersAoeHazard", AVOID)


if __name__ == "__main__":
    unittest.main()
