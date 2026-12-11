"""Wiring pins for TBF #1248 item 2: a member fallen through the floor is brought by the far bring.

The run leader hands a summon-turned walk that made no way to the far bring (`bring`) outside a regroup only for a
member more than `kFellThroughDzYd` below the lead bot whose own way back was read fresh and found none. Height alone is
no fall, and neither is a long path: the glue reads the member's own navmesh path to the lead bot at most once per
`kFellWayReadMs` (again at once when either end moved `kFellWayMoveYd` or the copy changed), and the policy requires a
fresh CONCLUSIVE failed read before the handoff. `fx::NoteMemberWay` decides what is conclusive: a query that could not
be made, a failed calculation and a fallback (a straight line or a shortcut) are no evidence either way, so an
unavailable navigation answer is never read as a fall — and neither is a corridor the core truncated at its point or
polygon budget (INCOMPLETE, ending short), which may hide a walk.

The queue entry remembers its source (`Run::farBringFell`): the dispatch can be held (an unread member slot, a lead bot
in a fight), and `FarBringTick` revalidates the fall before the teleport. It dispatches only on a fresh conclusive
no-way, clears the entry only on positive evidence (recovered, or gone from the party for good), and keeps it while the
member or its read is temporarily unreadable (`FellRecovered`, `MemberInRoster`); `FarBringPending` waits for it too.

`tools/test_dungeon_run_policy.cpp` proves the pure half:
`TestMemberWayReadIsConclusiveOnlyFromTheNavmesh` (no query, a failed calculation, a fallback and a truncated corridor ->
unknown; a confirmed no-path and a complete route -> known), `TestFellThroughTruncatedWayBackIsNoFall` (a truncated
switchback queues and dispatches no bring, while a queue already held is not fired on it),
`TestFellThroughMemberIsBroughtOutsideARegroup` (no path -> `bring`; a ramp path -> the old pause; a walkable switchback
-> no `bring`; a stale or unread read -> no `bring`; a route return on the member -> no handoff) and
`TestFellThroughHandoffRevalidatedBeforeTheBring` (a held dispatch drops a member on positive recovery, keeps it while
the member or read is unread, and never teleports on missing evidence).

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
        # One path read a member, cached: the same cadence the other per-bot reads use ...
        self.assertIn("MemberWayRead& read = c.state->memberWay[bot->GetGUID()];", read)
        self.assertIn("c.nowMs - read.atMs >= DungeonRun::kFellWayReadMs", read)
        # ... and again at once when either end moved enough or the member changed copy, so the answer is of where
        # the member stands now.
        self.assertIn("ai::PlanDistance(read.botX, read.botY, read.botZ, botX, botY, botZ) > DungeonRun::kFellWayMoveYd", read)
        self.assertIn("ai::PlanDistance(read.leadX, read.leadY, read.leadZ, leadX, leadY, leadZ) > DungeonRun::kFellWayMoveYd", read)
        self.assertIn("read.instanceId != bot->GetInstanceId()", read)
        self.assertIn("QueryPath(c, bot, leadX, leadY, leadZ)", read)
        # Only a conclusive answer is published; the pure half decides what that is.
        self.assertIn("fx::NoteMemberWay(p, leadX, leadY, leadZ, read.known, read.pathToLead, read.pathLenYd);", read)
        self.assertIn("m.pathToLead = read.pathToLead;", read)
        self.assertIn("m.pathLenYd = read.pathLenYd;", read)
        # The policy learns how old the read is, and only a conclusive one counts.
        self.assertIn("m.pathLeadRead = read.known;", read)
        self.assertIn("m.pathLeadAgeMs = c.nowMs >= read.atMs ? c.nowMs - read.atMs : 0;", read)
        # The path query honors CalculatePath's own answer.
        query = block(facts, "fx::PathObs QueryPath(", "// ---- a member's own way back")
        self.assertIn("out.calculated = PathCalculateCompat(path, x, y, z, false);", query)

    def test_an_unavailable_answer_is_no_fall_evidence(self):
        pure = text("forever/src/host/run/TbRunFactsPure.h")
        way = block(pure, "inline void NoteMemberWay(", "// The next approach hop along a path")
        self.assertIn("!p.valid || !p.calculated || DungeonRun::NavPathIsFallback(p.shortcut, p.notUsingPath)", way)
        self.assertIn("known = true;", way)
        self.assertIn("DungeonRun::NavPathReaches(p.noPath, p.incomplete, p.shortcut, p.notUsingPath, p.endX, p.endY, p.endZ, x, y, z)", way)
        self.assertIn("struct PathObs", pure)
        self.assertIn("bool calculated = false;", pure)

    def test_the_fall_needs_height_and_a_fresh_conclusive_failed_read(self):
        policy = text("runtime/DungeonRunPolicy.h")
        fall = block(policy, "inline bool FellThroughNoWalk(", "inline bool FellRecovered(")
        self.assertIn("m.dz < -kFellThroughDzYd", fall)
        self.assertIn("m.pathLeadRead", fall)
        self.assertIn("!m.pathToLead", fall)
        self.assertIn("m.pathLeadAgeMs <= kFellWayFreshMs", fall)
        # A complete path is a walk, however long: no length ratio decides a fall.
        self.assertNotIn("pathLenYd > 2.5f", fall)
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
        # The far bring's own gates still decide the teleport itself (never a new dispatch here), and the fall source
        # goes with the queue entry.
        self.assertIn("r.farBringDue.insert(it->first);", handoff)
        self.assertIn("r.farBringFell.insert(it->first);", handoff)

    def test_the_deferred_entry_revalidates_the_fall(self):
        policy = text("runtime/DungeonRunPolicy.h")
        # Pending: a fall entry keeps the ceilings waiting unless the member is positively recovered.
        pending = block(policy, "inline bool FarBringPending(const Run& r, const Facts& f)\n{", "inline bool FarBringStepLimit(")
        self.assertIn("r.farBringFell.count(name) && FellRecovered(*m)", pending)
        tick = block(policy, "inline bool FarBringTick(", "// The owner's wait rule:")
        # Only positive evidence removes the entry: recovered, or gone from the party for good. An unread member or
        # read keeps it.
        self.assertIn("r.farBringFell.count(*it) && (m ? FellRecovered(*m) : !MemberInRoster(f, *it));", tick)
        self.assertIn("it = (back || fellGone) ? r.farBringDue.erase(it) : std::next(it);", tick)
        self.assertIn("r.farBringFell.erase(*it);", tick)
        self.assertIn("r.farBringFell.clear();", tick)
        # And the teleport itself needs this tick's fresh conclusive no-way, never missing evidence.
        self.assertIn("if (r.farBringFell.count(m.name) && !FellThroughNoWalk(m))", tick)
        run = block(policy, "std::unordered_set<std::string> farBringDue;", "std::unordered_set<std::string> farBringUnreachable;")
        self.assertIn("std::unordered_set<std::string> farBringFell;", run)


if __name__ == "__main__":
    unittest.main()
