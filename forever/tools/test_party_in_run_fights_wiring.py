#!/usr/bin/env python3
"""Wiring pins for the party's fights in a bot-led run.

An add on a party member who is not the tank ends the careful pull for everyone and clears the pull's own marks, so the damage
bots assist the tank; the run's own holds (stay, come, move-direct, the lead's between-steps hold) bind out of combat only; a
player's stay and the pull's deliberate holds keep the combat engine's stay; the tank's loose-add pick takes a mob on the
healer first. The engine calls cannot run without a server, so these tests pin where each rule stands in the source.
"""
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
PULL_TRIGGERS = ROOT / "ai" / "playerbot" / "strategy" / "triggers" / "PullTriggers.cpp"
PULL_ACTIONS = ROOT / "ai" / "playerbot" / "strategy" / "actions" / "PullActions.cpp"
TANK_TARGET = ROOT / "ai" / "playerbot" / "strategy" / "values" / "TankTargetValue.cpp"
ORDERS = ROOT / "forever" / "src" / "host" / "TbOrders.cpp"
RUN_ORDERS = ROOT / "forever" / "src" / "host" / "run" / "TbRunOrders.cpp"


def code(path):
    source = Path(path).read_text()
    source = re.sub(r"/\*.*?\*/", "", source, flags=re.S)
    return re.sub(r"//[^\n]*", "", source)


def body(source, signature):
    """The braced body that follows the first match of `signature`."""
    match = re.search(signature, source)
    if not match:
        raise AssertionError("not found: " + signature)
    start = source.index("{", match.end() - 1)
    depth = 0
    for i in range(start, len(source)):
        if source[i] == "{":
            depth += 1
        elif source[i] == "}":
            depth -= 1
            if depth == 0:
                return source[start:i + 1]
    raise AssertionError("unbalanced: " + signature)


def branch(source, condition):
    """The braced block of the first `if (<condition>)`."""
    return body(source, r"if \(" + re.escape(condition) + r"\)\s*\{")


class AddEndsThePull(unittest.TestCase):
    def setUp(self):
        self.src = code(PULL_TRIGGERS)

    def test_pull_end_clears_the_marks_then_releases_the_party(self):
        end = body(self.src, r"bool PullEndTrigger::IsActive\(\)")
        add = branch(end, "MobOnAPartyMember(ai)")
        self.assertRegex(add, r"ClearPullMarks\(bot, strategy->GetTarget\(\)\);\s*ReleaseHeldPartyNow\(bot\);\s*return true;")
        # The add is read before the pull's own end conditions (the return leg), so it is not left to the window's clock.
        self.assertLess(end.index("MobOnAPartyMember(ai)"), end.index("IsPullBackIntent()"))

    def test_marks_cleared_only_on_the_pull_target(self):
        clear = body(self.src, r"void ClearPullMarks\(Player\* tank, Unit\* pullTarget\)")
        self.assertRegex(clear, r"if \(group->GetTargetIcon\(7\) == guid\)\s*group->SetTargetIcon\(7, ObjectGuid::Empty")
        self.assertIn('"explicit attack target"', clear)
        self.assertRegex(clear, r"if \(order->Get\(\) == guid\)\s*order->Set\(ObjectGuid::Empty\);")
        self.assertIn("member == tank", clear)

    def test_add_is_a_mob_on_a_non_tank_member(self):
        mob = body(self.src, r"bool MobOnAPartyMember\(PlayerbotAI\* ai\)")
        self.assertIn('"attacker of non-tank target"', mob)

    def test_anchor_releases_the_party_on_an_add(self):
        anchor = body(self.src, r"bool PullAnchorDoneTrigger::IsActive\(\)")
        add = branch(anchor, "MobOnAPartyMember(ai)")
        self.assertRegex(add, r"ReleaseHeldPartyNow\(bot\);\s*return true;")


class ScriptHoldsBindOutOfCombat(unittest.TestCase):
    def setUp(self):
        self.orders = code(ORDERS)

    def test_helper_drops_only_the_combat_engine_stay(self):
        helper = body(self.orders, r"void ScriptStayOutOfCombat\(PlayerbotAI\* ai\)")
        self.assertIn('HasStrategy("stay", BotState::BOT_STATE_NON_COMBAT)', helper)
        self.assertIn('ChangeStrategy("-stay", BotState::BOT_STATE_COMBAT)', helper)
        self.assertNotIn("BOT_STATE_REACTION", helper)
        self.assertEqual(helper.count("ChangeStrategy"), 1)

    def test_run_orders_that_hold_are_the_scripts(self):
        match = re.search(r"Run\(bot, ai, order\);\s*if \(([^{;]*?)\)\s*ScriptStayOutOfCombat\(ai\);", self.orders, re.S)
        self.assertIsNotNone(match, "the run's own stay/come/move-direct must drop the combat stay after they ran")
        condition = match.group(1)
        self.assertIn("order.fromRun", condition)
        for verb in ('"stay"', '"come"', '"move-direct"'):
            self.assertIn(verb, condition)
        for verb in ('"pull"', '"pullback"', '"hold"'):
            self.assertNotIn(verb, condition)

    def test_lead_hold_between_steps(self):
        self.assertRegex(self.orders, r'if \(RunLeads\(\)\.count\(guid\)\)[\s\S]{0,700}?SetMovementStrategy\("stay"\);\s*'
                                      r'ScriptStayOutOfCombat\(ai\);')

    def test_run_lead_teleport_hold(self):
        run = code(RUN_ORDERS)
        self.assertRegex(run, r'ai->SetMovementStrategy\("stay"\);\s*ai->ChangeStrategy\("-stay", BotState::BOT_STATE_COMBAT\);'
                              r'\s*lead->GetMotionMaster\(\)->Clear\(\);')

    def test_pull_holds_keep_the_combat_stay(self):
        hold = body(code(PULL_ACTIONS), r"void ai::PausePartyPullHold\(")
        self.assertIn('SetMovementStrategy("stay")', hold)
        self.assertNotIn('"-stay"', hold)
        self.assertNotIn("ScriptStayOutOfCombat", hold)

    def test_player_stay_order_untouched(self):
        # A plain `stay` order runs the chat stay (all three engines); only the dispatcher's fromRun check drops the
        # combat stay, so a player's own stay keeps it.
        run = body(self.orders, r"std::string Run\(Player\* bot, PlayerbotAI\* ai, Order const& o\)")
        self.assertNotIn("ScriptStayOutOfCombat", run)
        self.assertRegex(run, r'if \(o\.verb == "stay"\)\s*return act\("stay chat shortcut"')


class HealerFirstLooseAdd(unittest.TestCase):
    def test_loose_add_on_healer_before_distance(self):
        src = code(TANK_TARGET)
        loose = branch(src, "GetIntervalLevel(newUnit) == 2")
        self.assertLess(loose.index("OnHealer(newUnit)"), loose.index("GetDistance(newUnit)"))
        self.assertRegex(loose, r"if \(newOnHealer != oldOnHealer\)\s*return newOnHealer;")
        on_healer = body(src, r"bool OnHealer\(Unit\* unit\)")
        self.assertIn("PlayerbotAI::IsHeal(victim)", on_healer)
        self.assertIn("victim != ai->GetBot()", on_healer)


if __name__ == "__main__":
    unittest.main()
