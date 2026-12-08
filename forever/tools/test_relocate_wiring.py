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
        self.assertIn("IsolatedRescuePoint(info->createPosition.Loc)", body)
        self.assertIn("IsolatedRescuePoint(bot->m_homebind)", body)
        self.assertIn("ChooseRescueDestination", body)

    def test_farm_order_bounds_both_destinations(self):
        body = region(HOST, "bool MoveToStart(", "// A bot working a farm order")
        self.assertIn("sameMapOnly", body)
        self.assertIn("startOnOrderMap", body)
        self.assertIn("homeBindOnOrderMap", body)
        hopeless = region(HOST, "bool Hopeless(", "// A sub-10 bot woken")
        self.assertIn("MoveToStart(bot, orderHolds)", hopeless)

    def test_party_survives_a_refused_rescue(self):
        hopeless = region(HOST, "bool Hopeless(", "// A sub-10 bot woken")
        self.assertLess(hopeless.index("if (!moved)"), hopeless.index("LeaveBotOnlyGroup(bot)"))
        home = region(HOST, "bool LowbieHome(", "} // namespace")
        self.assertLess(home.index("if (!bot->TeleportTo(bot->m_homebind))"),
                        home.index("LeaveBotOnlyGroup(bot)"))
        self.assertIn("IsolatedRescuePoint(bot->m_homebind)", home)

    def test_policy_keeps_the_destination_order(self):
        self.assertIn("startOnOrderMap", POLICY)
        self.assertIn("homeBindOnOrderMap", POLICY)
        body = region(POLICY, "ChooseRescueDestination(", "}\n")
        self.assertLess(body.index("RescueDestination::Start"), body.index("RescueDestination::HomeBind"))


if __name__ == "__main__":
    unittest.main()
