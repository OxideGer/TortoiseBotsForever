"""Wiring pins for TBF #846: an add on a party member ends the careful pull, and the run's own holds never root a bot in a fight.

`tools/test_pull_join_window_policy.cpp`, `tools/test_engage_policy.cpp`, `tools/test_run_hold_policy.cpp`,
`tools/test_attacker_of_non_tank_policy.cpp` and `tools/test_dps_target_policy.cpp` prove the pure rules. The pins here
prove the glue a standalone test cannot run: the pull windows fill the party-add fact, the run marks every hold it
places and lifts it in a fight, and a pull's anchor hold is not mistaken for the run's.

Run: python3 -m unittest forever/tools/test_846_run_hold_wiring.py
"""
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
SRC = ROOT / "forever" / "src"


def text(rel):
    return (SRC / rel).read_text()


def block(source, marker, end_marker):
    start = source.index(marker)
    end = source.index(end_marker, start)
    return source[start:end]


class PullWindowsReadPartyAdds(unittest.TestCase):
    def test_the_lead_and_engage_windows_fill_the_party_add_fact(self):
        triggers = (ROOT / "ai" / "playerbot" / "strategy" / "triggers" / "PullTriggers.cpp").read_text()
        scan = block(triggers, "bool PartyMemberAddHit(", "}  // namespace")
        # A live, in-combat, not crowd-controlled mob whose victim is a live group member on the bot's map, and
        # neither the bot nor the tank nor the engage requester.
        self.assertIn('GetValue<std::list<ObjectGuid>>("attackers")', scan)
        self.assertIn("IsCrowdControlled(ai, unit)", scan)
        self.assertIn("victim == bot || victim == tank || victim == requester", scan)
        self.assertIn("member->GetGroup() != group", scan)
        # Both fact structures get it.
        engage = block(triggers, "if (ai->HasEngagePullWindow())", "const char* reason = ai::EngageReleaseReason(facts);")
        self.assertIn("facts.partyMemberHit = PartyMemberAddHit(ai, bot, tank, requester);", engage)
        lead = block(triggers, "ai::PullLeadFacts facts;", "const char* reason = ai::PullLeadReleaseReason(facts);")
        self.assertIn("facts.partyMemberHit = PartyMemberAddHit(ai, bot, tank, nullptr);", lead)

    def test_the_plain_pullback_window_releases_on_a_party_add(self):
        triggers = (ROOT / "ai" / "playerbot" / "strategy" / "triggers" / "PullTriggers.cpp").read_text()
        plain = block(triggers, "if (!ai->PullWindowLeadKeyed() && PartyMemberAddHit", "if (ai->PullWindowExpired")
        self.assertIn('SetPullReleaseReason("party-add")', plain)
        self.assertIn("return true;", plain)


class TheRunMarksItsOwnHolds(unittest.TestCase):
    def test_orders_marks_only_the_hold_verbs_and_clears_the_rest(self):
        orders = text("host/TbOrders.cpp")
        spec = block(orders, 'if (o.verb == "follow")\n    {\n        if (!o.arg.empty()', 'if (o.verb == "come")')
        self.assertIn('bool const holdOrder = o.verb == "stay" || o.verb == "come" || o.verb == "move-direct";', orders)
        self.assertIn("if (!holdOrder && ai->RunHoldActive())", orders)
        self.assertIn("NoteRunHold(bot, ai, o.fromRun);", spec)

    def test_the_lead_hold_is_the_runs(self):
        orders = text("host/TbOrders.cpp")
        hold = block(orders, "if (ShouldHoldLead(following, bot->IsInCombat(), pullActive))", "// M2:")
        self.assertIn('ai->SetMovementStrategy("stay");', hold)
        self.assertIn("ai->SetRunHoldActive(true);", hold)

    def test_the_rescue_and_the_end_of_a_bot_led_run_are_marked(self):
        self.assertIn("ai->SetRunHoldActive(true);", text("host/run/TbRunOrders.cpp"))
        stay = block(text("host/run/TbRun.cpp"), "uint32 StayParty(", "// R6 (review item 1)")
        self.assertIn("ai->SetRunHoldActive(!playerLed);", stay)

    def test_a_pull_hold_owns_its_stay_not_the_run(self):
        pull = (ROOT / "ai" / "playerbot" / "strategy" / "actions" / "PullActions.cpp").read_text()
        hold = block(pull, "if (!healer)", 'memberAi->StartPullWindow(')
        self.assertIn('memberAi->SetMovementStrategy("stay");', hold)
        self.assertIn("memberAi->SetRunHoldActive(false);", hold)
        self.assertIn("healerAi->SetRunHoldActive(false);", text("host/TbOrders.cpp"))


class TheFightLiftsTheRunHold(unittest.TestCase):
    def test_the_tick_lifts_and_the_mark_lifts_at_once(self):
        orders = text("host/TbOrders.cpp")
        tick = block(orders, "void BeforeEngineTick(Player* bot, PlayerbotAI* ai)", "// #313 (b)")
        self.assertIn("LiftRunHoldInFight(bot, ai);", tick)
        lift = block(orders, "void LiftRunHoldInFight(Player* bot, PlayerbotAI* ai)", "// The provenance")
        self.assertIn("run::RunHoldLifted(true, bot->IsInCombat(), MobsOnPartyMember(bot, ai))", lift)
        self.assertIn("ai->LiftRunHold();", lift)
        note = block(orders, "void NoteRunHold(", "std::string Run(")
        self.assertIn("ai->SetRunHoldActive(fromRun);", note)
        self.assertIn("LiftRunHoldInFight(bot, ai);", note)

    def test_the_lift_drops_stay_in_every_engine_and_keeps_a_pull_hold(self):
        ai = (ROOT / "ai" / "playerbot" / "PlayerbotAI.cpp").read_text()
        lift = block(ai, "void PlayerbotAI::LiftRunHold()", "std::string PlayerbotAI::HandleRemoteCommand")
        self.assertIn("runHoldActive_ = false;", lift)
        for engine in ("BOT_STATE_REACTION", "BOT_STATE_NON_COMBAT", "BOT_STATE_COMBAT"):
            self.assertIn(engine, lift)
        self.assertIn('ChangeStrategy("-stay"', lift)
        self.assertIn('positions.find("pull hold")', lift)
        self.assertIn("HasActiveMovementStrategy()", lift)
        self.assertIn('"+" + GetDefaultMovementStrategy()', lift)

    def test_a_movement_mode_change_ends_the_claim(self):
        # A chat `stay` the player gives the bot never goes through an order, so the claim must end where the movement
        # mode changes for every caller; the run's own callers mark it again afterwards.
        ai = (ROOT / "ai" / "playerbot" / "PlayerbotAI.cpp").read_text()
        setter = block(ai, "void PlayerbotAI::SetMovementStrategy(", 'if (movement == "follow")')
        self.assertIn("runHoldActive_ = false;", setter)


class TheSkullDefersToTheTanksFight(unittest.TestCase):
    def test_calculate_defers_the_skull_and_its_snap(self):
        dps = (ROOT / "ai" / "playerbot" / "strategy" / "values" / "DpsTargetValue.cpp").read_text()
        calc = block(dps, "Unit* DpsTargetValue::Calculate()", "Unit* DpsAoeTargetValue::Calculate()")
        self.assertIn("ai::SkullYieldsToTank(", calc)
        self.assertIn("rtiIsSkull && skullDefers", calc)
        self.assertIn("bool const skullAllowed = !skullDefers;", calc)
        self.assertIn("GeneralDpsStrategy strategy(ai, groupDps, skullAllowed);", calc)
        snap = block(dps, "bool CheckSkull(Unit* attacker)", "float Lifetime(Unit* unit)")
        self.assertIn("if (!skullAllowed)", snap)


if __name__ == "__main__":
    unittest.main()
