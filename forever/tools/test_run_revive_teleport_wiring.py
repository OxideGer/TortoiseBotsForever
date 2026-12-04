#!/usr/bin/env python3
"""Wiring pin for a revived member's run-back through the flooded cave.

A revived member walks back after the lead, and its follow uses the same swim route lowering as the run's walks
(WorldPosition::getPathStepFrom). A follow that finds no route through the water never hands its move to the core's swim, so the member
stands in the pool while the party waits at the regroup's gather ceiling, and the run pauses. The rule and its 5 yd / 30 s clock are pure
(ReviveWaterPolicy.h, tools/test_revive_water_policy.cpp); these checks pin that the run fills every gate from live state and that the
teleport cannot fire in a fight, under a boss tactic or during a breath surfacing.
"""
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
SRC = ROOT / "forever" / "src" / "host"
AI = ROOT / "ai" / "playerbot"


def text(path):
    return path.read_text()


def function_body(source, signature_regex):
    m = re.search(signature_regex, source)
    assert m, f"function not found: {signature_regex}"
    start = source.index("{", m.end() - 1 if source[m.end() - 1] == "{" else m.end())
    depth = 0
    for i in range(start, len(source)):
        if source[i] == "{":
            depth += 1
        elif source[i] == "}":
            depth -= 1
            if depth == 0:
                return source[start:i + 1]
    raise AssertionError("unbalanced braces")


class ReviveTeleportWiring(unittest.TestCase):
    def setUp(self):
        self.run = text(SRC / "run" / "TbRun.cpp")
        self.body = function_body(
            self.run, r"void TeleportStuckRevived\(RunRec& rec, Player\* lead, Group\* group, uint32 nowMs\)")

    def test_the_run_teleports_only_an_eligible_revived_bot(self):
        self.assertIn("BotMgr::Instance().RunningBack(slot.guid)", self.body)
        self.assertIn("BotMgr::Instance().IsBot(slot.guid)", self.body)
        self.assertIn("ai::revwater::Tracked(gate)", self.body)
        self.assertIn("ai::revwater::Tick(watch, member->GetDistance(lead), nowMs)", self.body)
        self.assertIn("!ai::revwater::MayFire(gate)", self.body)

    def test_the_gate_reads_every_condition(self):
        # The swim mode the rescue exists for, switched off by default.
        self.assertIn("gate.swimOn = sPlayerbotAIConfig.dungeonRunSwim", self.body)
        # (a) post-revive run-back, on the lead's map, still in the water.
        self.assertIn("gate.runningBack = BotMgr::Instance().RunningBack(slot.guid)", self.body)
        self.assertIn("gate.sameMap = member->GetMap() == lead->GetMap()", self.body)
        self.assertIn("gate.inWater = member->IsInWater() || member->IsUnderWater()", self.body)
        # (b) no fight, not its own (pet included) and not the run's.
        self.assertIn("gate.inCombat = InCombatWithPet(member) || PartyInCombat(rec)", self.body)
        # (c) no boss tactic owns its movement.
        self.assertIn("gate.bossMovementOwner = ai && ai::BossMovementOwnedByTactics(ai, member)", self.body)
        # (d) no breath surfacing under way.
        self.assertIn("gate.surfacingForBreath = ai && ai::SurfacingForBreath(ai)", self.body)

    def test_progress_is_distance_to_the_lead_not_movement(self):
        # The old rule restarted on any 1 yd of movement, which bobbed a surfacing bot's clock forever.
        self.assertNotIn("kReviveStuckMovedYd", self.run)
        self.assertNotIn("kReviveStuckMs", self.run)
        self.assertIn("member->GetDistance(lead)", self.body)

    def test_only_the_runs_own_members_are_moved(self):
        # A group joiner another commander or another live run holds is not the run's to teleport.
        self.assertIn("!rec.bound.count(slot.guid) || BotMgr::Instance().MasterOf(slot.guid) != rec.leader", self.body)

    def test_the_teleport_and_the_note(self):
        # allowCombat is false: the helper refuses a teleport if either end turns out to be fighting.
        self.assertIn("h4::TeleportBotNextTo(member, lead, false, answer, nullptr, false, true, true)", self.body)
        self.assertIn('Note(rec, nowMs, "revive-teleport"', self.body)
        # Fired or refused, the clock is dropped; a member out of the party stops being watched.
        self.assertIn("rec.reviveStuck.erase(", self.body)

    def test_the_tick_runs_it_before_the_facts_but_after_a_hand_order_check(self):
        call = self.run.index("TeleportStuckRevived(rec, lead, group, nowMs)")
        self.assertLess(call, self.run.index("if (!ReadFacts(rec, nowMs, facts))"))
        # A member the player just ordered must not be moved by the run's automation.
        self.assertLess(self.run.index("else if (OutsideOrder(rec, who, verb))"), call)

    def test_a_pause_drops_every_watch(self):
        # A pause freezes the run's ticks while the bots live on; a death and revival during it must not reuse an old clock. Every
        # pause cause (a policy pause included) lands in the paused branch of the tick.
        paused = self.run.index("---- paused: only the pauses that end by themselves are watched ----")
        clear = self.run.index("rec.reviveStuck.clear();")
        self.assertGreater(clear, paused)
        self.assertLess(clear, self.run.index("DungeonRun::CeilingFightOverWhilePaused"))

    def test_the_record_keeps_the_stall_window(self):
        hdr = text(SRC / "run" / "TbRun.h")
        self.assertIn("std::map<ObjectGuid, ai::revwater::Watch> reviveStuck;", hdr)
        self.assertIn('#include "ai/playerbot/policy/dungeon/ReviveWaterPolicy.h"', hdr)

    def test_the_owner_query_is_declared_and_defined(self):
        hdr = text(AI / "BossTacticsStand.h")
        self.assertIn("bool BossMovementOwnedByTactics(PlayerbotAI* ai, Player* bot);", hdr)
        slice = text(ROOT / "forever" / "src" / "slice" / "SliceBossTactics.cpp")
        body = function_body(slice, r"bool BossMovementOwnedByTactics\(PlayerbotAI\* ai,Player\* bot\)")
        self.assertIn("BossMovementOwnerOf(ai,bot)!=BossMover::None", body)


if __name__ == "__main__":
    unittest.main()
