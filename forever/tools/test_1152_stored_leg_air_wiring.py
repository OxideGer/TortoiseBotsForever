"""Wiring pins for #1152: a stored route leg whose points hang in the air is never flown, and never retried forever.

When the navmesh cannot reach a stored leg's end, the route replay keeps the stored points (a straight line). A bad
travel point thousands of yards above the ground (z 17478 over Northshire) then lifted pool bots into the sky until the
stuck teleport. The fallback checks the end and the highest stored point against the ground or water under it and walks
the stored prefix before a floating point instead of flying it. A map with no static surface under a point answers
INVALID_HEIGHT: that is a missing sample, not ground far below, so a taxi-landed bot standing on Rut'theran's dock (z
26, surface -200000) is not refused every tick.

The refusal also had no way out when the stored point floated right ahead: the travel action's mesh-hop rescue reset the
move-retry budget on every hop, so the 6-fail drop never fired (Rageie, 1781 refusals in 17 min). A repeated hop to the
same corrected point is now no step.

Run: python3 -m unittest forever/tools/test_1152_stored_leg_air_wiring.py
"""
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
MOVE = (ROOT / "ai/playerbot/strategy/actions/MovementActions.cpp").read_text()
POLICY = (ROOT / "ai/playerbot/RouteReplayPolicy.h").read_text()
REPICK = (ROOT / "ai/playerbot/TravelRepickPolicy.h").read_text()
TRAVEL = (ROOT / "ai/playerbot/strategy/actions/MoveToTravelTargetAction.cpp").read_text()
TRAVEL_H = (ROOT / "ai/playerbot/strategy/actions/MoveToTravelTargetAction.h").read_text()


class StoredLegAirGuard(unittest.TestCase):
    def test_the_fallback_skips_a_missing_surface(self):
        start = MOVE.index("if (ReplayStoredLeg(bot, botPos, path, replayedGoal, replayPath))")
        fallback = MOVE[start:MOVE.index("route replay kept the stored leg", start)]
        self.assertIn("map->GetWaterOrGroundLevel(bot->GetPhaseShift()", fallback)
        self.assertIn("ai::StoredLegHangsInTheAir(path[i].getZ(), surface)", fallback)
        # The old guard refused whenever the surface was INVALID_HEIGHT, which
        # is exactly the dock case: no static sample is no evidence of air.
        self.assertNotIn("surface <= INVALID_HEIGHT", fallback)

    def test_a_floating_point_is_bypassed_not_flown(self):
        start = MOVE.index("if (ReplayStoredLeg(bot, botPos, path, replayedGoal, replayPath))")
        fallback = MOVE[start:MOVE.index("route replay kept the stored leg", start)]
        self.assertIn("path.resize(airAt);", fallback)
        self.assertIn("if (path.size() < 2)", fallback)
        self.assertIn("replayLog.moveFailReason = MOVE_FAIL_INVALID_DEST;", fallback)
        self.assertIn("return false;", fallback)

    def test_the_limit_and_verdict_are_policy(self):
        self.assertIn("constexpr float kStoredLegMaxAirYd = 15.0f;", POLICY)
        self.assertIn("inline bool StoredLegHangsInTheAir(float pointZ, float surfaceZ)", POLICY)
        self.assertIn("if (surfaceZ <= -100000.0f)\n            return false;", POLICY)
        self.assertNotIn("static constexpr float kStoredLegMaxAirYd", MOVE)


class RepeatedMeshHopGuard(unittest.TestCase):
    def test_the_hop_is_checked_before_the_teleport(self):
        start = TRAVEL.index("if (!onMesh.ClosestCorrectPoint(2.0f, 3.0f")
        hop = TRAVEL[start:TRAVEL.index("bot->TeleportTo(", start)]
        self.assertIn("ai::MeshHopRepeats(lastHopX, lastHopY, lastHopZ, lastHopAt,", hop)
        self.assertIn("return false;", hop)

    def test_a_successful_hop_is_remembered(self):
        self.assertIn("WorldPosition hop = botPos;", TRAVEL)
        self.assertIn("lastHopX = hop.getX();", TRAVEL)
        self.assertIn("lastHopAt = now;", TRAVEL)
        self.assertIn("time_t lastHopAt = 0;", TRAVEL_H)
        self.assertIn("constexpr time_t kMeshHopRepeatSeconds = 60;", REPICK)


if __name__ == "__main__":
    unittest.main()
