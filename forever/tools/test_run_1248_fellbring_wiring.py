"""Wiring pins for TBF #1248 item 2: a member fallen through the floor is brought by the far bring.

The run leader hands a summon-turned walk that made no way to the far bring (`bring`) outside a regroup only for a
member more than `kFellThroughDzYd` below the lead bot that has no walk back to it. Height alone is no fall: the glue
reads the member's own navmesh path to the lead bot (a ramp or stairs down there make one), at most once per 5 s, and
the policy requires that read to fail (or to make no way) before the handoff. A member the plan's own walk back
already moves is walking, never fallen.

`tools/test_dungeon_run_policy.cpp` proves the pure half:
`TestFellThroughMemberIsBroughtOutsideARegroup` (no path -> `bring`; a ramp path -> the old pause; a path that makes
no way -> `bring`; a route return on the member -> no handoff).

Run: python3 -m unittest forever/tools/test_run_1248_fellbring_wiring.py
"""
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent


def text(rel):
    return (ROOT / rel).read_text()


def block(source, marker, end_marker):
    start = source.index(marker)
    end = source.index(end_marker, start)
    return source[start:end]


class FellThroughReadsAWayBack(unittest.TestCase):
    def test_the_glue_reads_the_path_only_for_a_deep_below_member(self):
        facts = text("forever/src/host/run/TbRunFacts.cpp")
        call = block(facts, "// A member this far below the lead bot may have fallen through the floor",
            "m.inCombat = e.inCombat;")
        self.assertIn("sameMap && !e.isLead && m.dz < -DungeonRun::kFellThroughDzYd", call)
        self.assertIn("ReadMemberWayBack(c, bot, lead, m);", call)
        read = block(facts, "void ReadMemberWayBack(", "// ---- creature -> plain observation ----")
        # One path read a member, cached: the same 5 s cadence the other per-bot reads use.
        self.assertIn("MemberWayRead& read = c.state->memberWay[bot->GetGUID()];", read)
        self.assertIn("c.nowMs - read.atMs >= 5000", read)
        self.assertIn("QueryPath(c, bot, lead->GetPositionX(), lead->GetPositionY(), lead->GetPositionZ())", read)
        self.assertIn("DungeonRun::NavPathReaches(p.noPath, p.incomplete, p.shortcut, p.notUsingPath, p.endX, p.endY, p.endZ,", read)
        self.assertIn("m.pathToLead = read.pathToLead;", read)
        self.assertIn("m.pathLenYd = read.pathLenYd;", read)
        # A path that reaches the lead bot but is no walk is still "no way" to the policy: the length goes with it.
        self.assertIn("read.pathLenYd = p.lengthYd;", read)

    def test_the_fall_needs_height_and_no_walk(self):
        policy = text("runtime/DungeonRunPolicy.h")
        fall = block(policy, "inline bool FellThroughNoWalk(", "inline void UpdateSummonWalks(")
        self.assertIn("m.dz < -kFellThroughDzYd", fall)
        self.assertIn("!m.pathToLead || m.pathLenYd > 2.5f * m.yd", fall)
        walk = block(policy, "// The run's own planned walk back owns the member",
            "inline void UpdateSummonWalks(")
        self.assertIn("r.routeReturn.count(name)", walk)
        self.assertIn("r.routeReturnResumeFromSummon.count(name)", walk)
        self.assertIn("r.summonRouteDue.count(name)", walk)

    def test_the_handoff_keeps_its_gates(self):
        policy = text("runtime/DungeonRunPolicy.h")
        handoff = block(policy, "// dispatch gate holds it while a slot is unread.",
            "it = r.summonWalks.erase(it);")
        self.assertIn("r.regroup || (FellThroughNoWalk(*m) && !OnPlannedWalk(r, it->first))", handoff)
        for gate in ("f.players.empty()", "!f.raid.on", "f.reviveRouteReturn"):
            self.assertIn(gate, handoff)
        # The far bring's own gates still decide the teleport itself (never a new dispatch here).
        self.assertIn("r.farBringDue.insert(it->first);", handoff)


if __name__ == "__main__":
    unittest.main()
