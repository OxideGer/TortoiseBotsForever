"""Wiring pins for the farm spot planner: spots scored by expected items per
minute, dangerous spots skipped, and a farm order nowhere safe refused."""
import pathlib
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
FARM = (ROOT / "forever/src/host/TbHostGuildOrderFarm.cpp").read_text()
ADDON = (ROOT / "forever/src/host/TbAddonOrders.cpp").read_text()


class FarmSpotWiring(unittest.TestCase):
    def test_danger_grid_built_with_the_source_index(self):
        self.assertIn("IndexDangerSpawns(index);", FARM)

    def test_zone_ranked_by_best_safe_spot(self):
        self.assertIn("zone.spotScore = spot->second;", FARM)
        self.assertIn("SpotDangerousFor(spot, team, botLevel)", FARM)

    def test_farm_order_nowhere_safe_is_refused(self):
        self.assertIn("if (type == OrderType::Farm && !spotZones.empty() && safeSpotZones.empty())", FARM)
        self.assertIn("too dangerous for this bot's level", ADDON)
        self.assertIn("plan.verdict = OrderReason::Dangerous;", FARM)

    def test_next_point_by_score_not_distance(self):
        self.assertIn("float const score = FarmSpotScore(yield, std::sqrt(distance));", FARM)
        self.assertIn("if (SpotDangerousFor(spot, bot->GetTeam(), bot->GetLevel()))", FARM)

    def test_zone_team_inherits_its_parent(self):
        # A spawn's area is usually a sub-area that carries no team; reading
        # the row alone planned an enemy home zone (Durotar for an Alliance
        # bot) as contested. The slice team must use the zone fallback the
        # core's enemy-home rule uses.
        self.assertIn("AreaTeamInheritedWL4(area)", FARM)
        self.assertNotIn("uint32_t const team = AreaTeamWL4(area);", FARM)
        helpers = (ROOT / "forever/src/host/TbTravelHelpers.h").read_text()
        self.assertIn("inline uint32 AreaTeamInheritedWL4(AreaTableEntry const* area)", helpers)
        self.assertIn("if (team != AREATEAM_NONE || !area || !area->ParentAreaID)", helpers)
        self.assertIn("AreaTeamWL4(AreaDbEntryWL4(area->ParentAreaID))", helpers)

    def test_giving_up_the_leg_never_holds_the_trip_lock(self):
        # GiveUpFarmLeg clears the trip under TripMutex: calling it with the
        # lock held deadlocked the world thread.
        travel = FARM[FARM.index("std::unique_lock<std::mutex> lock(TripMutex());"):]
        travel = travel[:travel.index("\n}\n")]
        self.assertEqual(travel.count("GiveUpFarmLeg("), travel.count("lock.unlock();\n            GiveUpFarmLeg("))
        self.assertNotIn("std::lock_guard<std::mutex> lock(TripMutex());\n    std::unique_ptr<Trip>& tripPtr", FARM)


if __name__ == "__main__":
    unittest.main()
