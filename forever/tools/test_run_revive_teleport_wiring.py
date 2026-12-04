#!/usr/bin/env python3
"""Wiring pin for a revived member's run-back through the flooded cave.

A revived member walks back after the lead, and its follow uses the same swim route lowering as the run's walks
(WorldPosition::getPathStepFrom). A follow that finds no route through the water never hands its move to the core's swim, so the member
stands in the pool while the party waits at the regroup's gather ceiling, and the run pauses. A bot that was revived and makes no
progress in the water for 30 s is put beside the lead once: bots only, never the commander, a real player or the lead itself.
"""
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
SRC = ROOT / "forever" / "src" / "host"


def text(rel):
    return (SRC / rel).read_text()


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
    def test_the_run_teleports_a_stuck_revived_bot(self):
        run = text("run/TbRun.cpp")
        body = function_body(run, r"void TeleportStuckRevived\(RunRec& rec, Player\* lead, Group\* group, uint32 nowMs\)")
        self.assertIn("BotMgr::Instance().RunningBack(slot.guid)", body)
        self.assertIn("BotMgr::Instance().IsBot(slot.guid)", body)
        self.assertIn("member->IsInWater()", body)
        self.assertIn("member->IsUnderWater()", body)
        self.assertIn("kReviveStuckMs = 30000", run)
        self.assertIn("h4::TeleportBotNextTo(member, lead, false, answer, nullptr, true, true, true)", body)
        self.assertIn('Note(rec, nowMs, "revive-teleport"', body)
        # A member that reached the water's edge, was not revived, or left stops being watched.
        self.assertIn("rec.reviveStuck.erase(", body)

    def test_the_tick_runs_it_before_the_facts(self):
        run = text("run/TbRun.cpp")
        self.assertLess(run.index("TeleportStuckRevived(rec, lead, group, nowMs)"),
                        run.index("if (!ReadFacts(rec, nowMs, facts))"))

    def test_the_record_keeps_the_stall(self):
        hdr = text("run/TbRun.h")
        self.assertIn("struct ReviveStuck { float x = 0.0f, y = 0.0f, z = 0.0f; uint32 sinceMs = 0; };", hdr)
        self.assertIn("std::map<ObjectGuid, ReviveStuck> reviveStuck;", hdr)


if __name__ == "__main__":
    unittest.main()
