#!/usr/bin/env python3
"""Wiring checks for a farm trip that never starts or never gets closer.

An order trip the travel layer never walks (a missing engine target, a zone
across water, a bot parked in a city) used to hold the order for its full
distance budget per zone: a 4-15 minute floor/cap per zone, cycling the plan
for half an hour. The leg now also watches real progress: a trip that does
not close the distance for a couple of minutes marks its zone unreachable for
the order, the next plan entry runs, and a plan with no reachable zone left
ends the order cant/noprogress.

Run:
  python3 -m unittest forever/tools/test_guild_order_tripstall_wiring.py
  python3 forever/tools/test_guild_order_tripstall_wiring.py --mutate   # must FAIL (exit non-zero)
"""
import pathlib
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
MUTATE = False

GIVEUP_POLICY = ROOT / "runtime/GuildOrderGiveUpPolicy.h"
SOURCES_POLICY = ROOT / "runtime/GuildOrderSourcesPolicy.h"
FARM_CPP = ROOT / "forever/src/host/TbHostGuildOrderFarm.cpp"
ORDERS_CPP = ROOT / "forever/src/host/TbHostGuildOrders.cpp"
GIVEUP_TEST = ROOT / "tools/test_guild_order_giveup_policy.cpp"
SOURCES_TEST = ROOT / "tools/test_guild_order_sources_policy.cpp"


def read(path):
    return path.read_text(encoding="utf-8")


def compile_and_run(source, name):
    if shutil.which("g++") is None:
        raise unittest.SkipTest("no g++")
    build = pathlib.Path(tempfile.mkdtemp(prefix="guild-order-tripstall-"))
    command = ["g++", "-std=c++20", "-O1", "-Wall", "-Wextra", "-I", str(ROOT)]
    command += [str(source), "-o", str(build / name)]
    built = subprocess.run(command, capture_output=True, text=True, timeout=180)
    if built.returncode != 0:
        raise AssertionError("compile failed:\n" + built.stdout + built.stderr)
    ran = subprocess.run([str(build / name)], capture_output=True, text=True, timeout=120)
    if ran.returncode != 0:
        raise AssertionError("the pure test failed:\n" + ran.stdout + ran.stderr)


class TestGuildOrderTripStall(unittest.TestCase):
    def test_pure_rules(self):
        compile_and_run(GIVEUP_TEST, "test_guild_order_giveup_policy")
        compile_and_run(SOURCES_TEST, "test_guild_order_sources_policy")

    def test_stall_window_is_flat_and_short(self):
        policy = read(GIVEUP_POLICY)
        if MUTATE:
            policy = policy.replace("inline constexpr uint32_t kFarmTripStallMs = 2 * 60 * 1000;",
                                    "inline constexpr uint32_t kFarmTripStallMs = kFarmTripBudgetMaxMs;")
        self.assertIn("inline constexpr uint32_t kFarmTripStallMs = 2 * 60 * 1000;", policy)
        self.assertIn("inline bool FarmTripStalled(uint32_t stallSinceMs, uint32_t nowMs)", policy)
        self.assertIn("return stallSinceMs != 0 && nowMs - stallSinceMs >= kFarmTripStallMs;", policy)

    def test_a_stall_skips_the_zone(self):
        policy = read(SOURCES_POLICY)
        if MUTATE:
            policy = policy.replace("return FarmZoneStalled(failures, nowMs) ||",
                                    "return false ||")
        self.assertIn("inline bool FarmZoneStalled(std::vector<FarmZoneTargetFailure> const& failures, uint32_t nowMs)", policy)
        self.assertIn("return FarmZoneStalled(failures, nowMs) ||", policy)
        self.assertIn("inline void RecordFarmZoneStall(std::vector<FarmZoneTargetFailure>& failures, uint32_t nowMs)", policy)
        # The stall marker names no point, so it never counts as one of the two.
        self.assertIn("if (failures[i].stalled || !FarmZoneFailureFresh(failures[i].failedAtMs, nowMs))", policy)
        self.assertIn("if (!failure.stalled && failure.point == point)", policy)

    def test_zone_unreachable_records_the_stall_for_the_planner(self):
        orders = read(ORDERS_CPP)
        if MUTATE:
            orders = orders.replace(
                "RecordFarmZoneStall(s.farmZoneFailures[FarmFailureKey(botGuidLow, zoneId)],",
                "RecordNothing(s.farmZoneFailures[FarmFailureKey(botGuidLow, zoneId)],")
        self.assertIn("RecordFarmZoneStall(s.farmZoneFailures[FarmFailureKey(botGuidLow, zoneId)],", orders)

    def test_farm_trip_checks_progress_and_ends_the_leg(self):
        farm = read(FARM_CPP)
        if MUTATE:
            farm = farm.replace(
                "else if (!arrived && TortoiseBots::GuildOrders::FarmTripStalled(trip.travelStallSinceMs, nowMs))",
                "else if (false)")
        # The stall clock runs beside the distance budget, also inside the zone.
        self.assertIn("uint32_t travelStallSinceMs = 0;", farm)
        self.assertIn("trip.travelStallSinceMs = nowMs ? nowMs : 1;", farm)
        self.assertIn("FarmTripStalled(trip.travelStallSinceMs, nowMs)", farm)
        self.assertIn("if (!inZone && trip.travelBudgetMs && nowMs - trip.travelStartMs >= trip.travelBudgetMs)", farm)
        # A boat/tram wait is not a stall.
        self.assertIn("WaitingForTransport(ai)", farm)
        self.assertIn("ai::PathNodeType::NODE_TRANSPORT", farm)
        # No reachable zone left: cant/noprogress, not another cycle.
        self.assertIn("bool PlanZonesUnreachable(uint32_t botGuidLow, std::vector<FarmZone> const& zones, uint32_t nowMs)", farm)
        self.assertIn("if (PlanZonesUnreachable(botGuidLow, plan.zones, nowMs))", farm)
        self.assertIn("GiveUpFarmLeg(bot, botGuidLow, itemId);", farm)
        self.assertIn("farm-zones-unreachable", farm)
        # The leg still runs when every planned zone is skipped, so it can end
        # the order with the travel reason instead of parking it as nosource.
        self.assertIn("if (PlanZonesUnreachable(botGuidLow, zones, nowMs))", farm)
        # A zone served by the bot's own flight master is reachable.
        self.assertIn("if (zoneNode == botTaxiNode)\n        return true;", farm)

    def test_cross_continent_zones_are_not_planned_and_far_reach_is_a_known_flight(self):
        farm = read(FARM_CPP)
        # The farm leg walks the bot's own continent: a zone on another map
        # is never planned, so no order is accepted for a zone it cannot
        # reach (the old plan idled until the order's clock ran out).
        self.assertIn("if (slice.mapId != botPos.GetMapId())", farm)
        # The reach test boards the same multi-hop taxi route the travel
        # layer does; a direct edge is not required.
        sources = read(SOURCES_POLICY)
        if MUTATE:
            sources = sources.replace("return in.walkYd - (in.toMasterYd + in.fromLandingYd) >= kFarmFlightSavedYd;",
                                      "return true;")
        self.assertIn("inline bool FarmZoneTravelReachable(FarmZoneTravelInputs const& in)", sources)
        self.assertIn("if (!in.onBotMap || in.walkYd < 0.0f)", sources)
        self.assertIn("return in.walkYd - (in.toMasterYd + in.fromLandingYd) >= kFarmFlightSavedYd;", sources)
        self.assertIn("tbhost::taxi::NodeRoute(bot, botTaxiNode, zoneNode).size() < 2", farm)
        self.assertIn("FarmZoneTravelReachable(reach)", farm)

        # The flight plan flies to the nearest KNOWN node (the destination's
        # own master may never have been visited) over the complete route,
        # and an order trip may land in a zone the bot has outgrown.
        mover = read(ROOT / "ai/playerbot/strategy/actions/MoveToTravelTargetAction.cpp")
        self.assertIn("tbhost::taxi::NearestKnownNode(bot, location.GetMapId()", mover)
        self.assertIn("tbhost::taxi::NodeRoute(bot, fromNode, toNode)", mover)
        self.assertIn('AI_VALUE2(std::string, "manual string", "future travel purpose") == "guild order"', mover)
        self.assertIn("destinationUsable = destZoneLevel &&", mover)
        self.assertIn("orderTrip);", mover)


if __name__ == "__main__":
    if "--mutate" in sys.argv:
        MUTATE = True
        sys.argv.remove("--mutate")
    unittest.main()
