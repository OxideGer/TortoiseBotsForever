"""Wiring pins for #1152: a stored route leg whose points hang in the air is refused, never flown.

When the navmesh cannot reach a stored leg's end, the route replay keeps the stored points (a straight line). A bad
travel point thousands of yards above the ground (z 17478 over Northshire) then lifted pool bots into the sky until the
stuck teleport. The pins prove that the fallback checks the end and the highest stored point against the ground or water
under it and refuses the leg before the "kept the stored leg" path runs.

Run: python3 -m unittest forever/tools/test_1152_stored_leg_air_wiring.py
"""
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
MOVE = (ROOT / "ai/playerbot/strategy/actions/MovementActions.cpp").read_text()


class StoredLegAirGuard(unittest.TestCase):
    def test_the_fallback_refuses_a_leg_in_the_air(self):
        start = MOVE.index("if (ReplayStoredLeg(bot, botPos, path, replayedGoal, replayPath))")
        fallback = MOVE[start:MOVE.index("route replay kept the stored leg", start)]
        self.assertIn("map->GetWaterOrGroundLevel(bot->GetPhaseShift()", fallback)
        self.assertIn("path[i].getZ() - surface > kStoredLegMaxAirYd", fallback)
        self.assertIn("surface <= INVALID_HEIGHT", fallback)
        self.assertIn("replayLog.moveFailReason = MOVE_FAIL_INVALID_DEST;", fallback)
        self.assertIn("return false;", fallback)

    def test_the_limit_is_a_ledge_not_a_mountain(self):
        self.assertIn("static constexpr float kStoredLegMaxAirYd = 15.0f;", MOVE)


if __name__ == "__main__":
    unittest.main()
