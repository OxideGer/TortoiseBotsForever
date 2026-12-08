#!/usr/bin/env python3
"""Wiring pins for the post-revive rescue's destination choice (#1075).

The rule itself is pure: ai/playerbot/policy/death/RelocationPolicy.h (checked by
tools/test_relocation_policy.cpp). This file pins where the host applies it: both sub-10 destinations are
filtered, a live farm order's map bounds both of them too, and a refused rescue leaves the bot's party whole.

Run: python3 -m unittest forever/tools/test_relocate_wiring.py
"""
import pathlib
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
HOST_PATH = ROOT / "forever/src/host/TbHostRelocate.cpp"
POLICY_PATH = ROOT / "ai/playerbot/policy/death/RelocationPolicy.h"


def read(path):
    if not path.exists():
        raise AssertionError("missing " + str(path))
    return path.read_text()


HOST = read(HOST_PATH)
POLICY = read(POLICY_PATH)


def region(text, start, end):
    begin = text.index(start)
    return text[begin:text.index(end, begin)]


class RescueDestinations(unittest.TestCase):
    def test_both_destinations_are_filtered(self):
        body = region(HOST, "bool MoveToStart(", "// A bot working a farm order")
        self.assertIn("IsolatedRescuePoint(info->createPosition.Loc, 0, 0)", body)
        self.assertIn("IsolatedRescuePoint(bot->m_homebind, homeBindZone, bot->m_homebindAreaId)", body)
        self.assertIn("homeBindZone = StoredZoneOf(bot->m_homebindAreaId)", body)
        self.assertIn("ChooseRescueDestination", body)

    def test_a_cold_tile_is_judged_by_the_stored_answers(self):
        # No terrain read per destination: a validated spot carries its row zone and landed area, the home bind its
        # stored area, and a point nothing places is skipped instead of allowed.
        helper = region(HOST, "bool IsolatedRescuePoint(", "// The validated rescue point filter")
        self.assertEqual(helper.count("GetArea()"), 1)
        self.assertLess(helper.index("if (!storedZoneId && !storedAreaId)"), helper.index("GetArea()"))
        self.assertIn("JudgeRescuePoint(storedZoneId, storedAreaId, liveZoneId, liveAreaId", helper)
        self.assertIn("RescuePointVerdict::Unplaceable", helper)
        self.assertIn("return true;", helper)
        alt = read(ROOT / "forever/src/host/TbHostAltLevelZone.cpp")
        self.assertIn("spot.area = loaded.area;", alt)

    def test_an_empty_list_costs_no_terrain_read(self):
        # The shipped default has no listed zone: the filter passes the point before reading any terrain.
        helper = region(HOST, "bool IsolatedRescuePoint(", "// The validated rescue point filter")
        short_circuit = "if (sPlayerbotAIConfig.isolatedStartZones.empty())"
        self.assertIn(short_circuit, helper)
        self.assertLess(helper.index(short_circuit), helper.index("GetArea()"))
        self.assertLess(helper.index(short_circuit), helper.index("JudgeRescuePoint"))

    def test_farm_order_bounds_both_destinations(self):
        body = region(HOST, "bool MoveToStart(", "// A bot working a farm order")
        self.assertIn("sameMapOnly", body)
        self.assertIn("startOnOrderMap", body)
        self.assertIn("homeBindOnOrderMap", body)
        hopeless = region(HOST, "bool Hopeless(", "// A sub-10 bot woken")
        self.assertIn("MoveToStart(bot, orderHolds)", hopeless)
        # The selector sees both destinations: the old start-only early return would hide a same-map bind.
        self.assertNotIn("its start is on map", hopeless)

    def test_level_ten_rescue_points_are_filtered(self):
        hopeless = region(HOST, "bool Hopeless(", "// A sub-10 bot woken")
        self.assertIn("&RescuePointAllowed", hopeless)
        self.assertIn("allowIsolatedCustomStartingZones ? nullptr", hopeless)
        alt = read(ROOT / "forever/src/host/TbHostAltLevelZone.cpp")
        body = region(alt, "bool TryRelocate(", "} // namespace altlevelzone")
        self.assertIn("PointAllowed pointAllowed", body)
        self.assertIn("remove_if", body)
        self.assertIn("spot.zone, spot.area, spot.map, spot.x, spot.y, spot.z", body)

    def test_lowbie_home_stays_on_the_farm_map(self):
        home = region(HOST, "bool LowbieHome(", "} // namespace")
        self.assertIn("LiveFarmOrder(bot)", home)
        self.assertIn("bot->m_homebind.GetMapId() != bot->GetMapId()", home)

    def test_party_survives_a_refused_rescue(self):
        hopeless = region(HOST, "bool Hopeless(", "// A sub-10 bot woken")
        self.assertLess(hopeless.index("if (!moved)"), hopeless.index("LeaveBotOnlyGroup(bot)"))
        home = region(HOST, "bool LowbieHome(", "} // namespace")
        self.assertLess(home.index("if (!bot->TeleportTo(bot->m_homebind))"),
                        home.index("LeaveBotOnlyGroup(bot)"))
        self.assertIn("IsolatedRescuePoint(bot->m_homebind, StoredZoneOf(bot->m_homebindAreaId), bot->m_homebindAreaId)", home)

    def test_policy_keeps_the_destination_order(self):
        self.assertIn("startOnOrderMap", POLICY)
        self.assertIn("homeBindOnOrderMap", POLICY)
        body = region(POLICY, "ChooseRescueDestination(", "}\n")
        self.assertLess(body.index("RescueDestination::Start"), body.index("RescueDestination::HomeBind"))


if __name__ == "__main__":
    unittest.main()
