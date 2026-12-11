"""Wiring pins for TBF #1248 item 2: a member fallen through the floor is brought by the far bring.

The run leader hands a summon-turned walk that made no way to the far bring (`bring`) outside a regroup only for a
member more than `kFellThroughDzYd` below the lead bot whose own way back was read fresh and PROVED route-less. Height
alone is no fall, and neither is a long path: the glue reads the member's own navmesh path to the lead bot at most once
per `kFellWayReadMs` (again at once when either end moved `kFellWayMoveYd` or the copy changed). `fx::NoteMemberWay`
decides what the read proves: a query that could not be made, a failed calculation, a fallback (a straight line or a
shortcut), a far-from-mesh end, a corridor cut at the core's point or polygon budget, and every bare no-path are no
evidence. The pinned core's own failure result is a bare `PATHFIND_NOPATH` (a failed Detour findPath builds a shortcut
and overwrites the type): only the search's own exhausted corridor (its incomplete reason says the polygon route stopped
on another polygon) is the positive proof a teleport may stand on.

A stalled walk whose way back has no answer yet is kept as a bounded pending route check (`Run::summonFallPendingMs`,
`kFellWayGraceMs`), so the next read can prove the fall or find the ramp instead of the recovery being dropped.

The queue entry remembers its source (`Run::farBringFell`): the dispatch can be held (an unread member slot, a lead bot
in a fight), and `FarBringTick` revalidates the fall before the teleport through the single predicate `FellProven`. It
dispatches only on a fresh proof, clears the entry only on positive evidence (recovered, or gone from the party for
good), and keeps it while the member or its read is temporarily unreadable (`FellRecovered`, `MemberInRoster`);
`FarBringPending` waits for it too.

`tools/test_dungeon_run_policy.cpp` proves the pure half: `TestMemberWayReadProofTable` (every answer kind: no query, a
failed calculation, a fallback, a bare no-path, no-path plus incomplete, a truncated corridor, a far-from-mesh end, the
exhausted corridor, a complete route), `TestFellProvenTable` (the single authorization over its member facts),
`TestFellThroughTruncatedWayBackIsNoFall`, `TestFellThroughMemberIsBroughtOutsideARegroup`,
`TestFellThroughHandoffRevalidatedBeforeTheBring`, `TestFellThroughUnknownReadAtExpiryStaysPending` (the bounded pending
route check: unknown at expiry, then a proof or a walk, and the grace's end) and `TestFellThroughUnreadWayBackIsBounded`.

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
        # Both published facts come from the pure half: conclusive, and the positive proof of no route.
        self.assertIn("fx::NoteMemberWay(p, leadX, leadY, leadZ, read.known, read.pathToLead, read.pathLenYd, read.noWalk);", read)
        self.assertIn("m.pathToLead = read.pathToLead;", read)
        self.assertIn("m.pathLenYd = read.pathLenYd;", read)
        self.assertIn("m.pathLeadRead = read.known;", read)
        self.assertIn("m.pathLeadNoWalk = read.noWalk;", read)
        self.assertIn("m.pathLeadAgeMs = c.nowMs >= read.atMs ? c.nowMs - read.atMs : 0;", read)
        # The path query honors CalculatePath's own answer, the far-from-mesh bits and the core's incomplete reason.
        query = block(facts, "fx::PathObs QueryPath(", "// ---- a member's own way back")
        self.assertIn("out.calculated = PathCalculateCompat(path, x, y, z, false);", query)
        self.assertIn("out.farFromPoly = (type & (PATHFIND_FARFROMPOLY_START | PATHFIND_FARFROMPOLY_END)) != 0;", query)
        self.assertIn("PathIncompleteReasonCompat(path).rfind(\"the polygon route (\", 0) == 0", query)

    def test_an_unavailable_answer_is_no_fall_evidence(self):
        pure = text("forever/src/host/run/TbRunFactsPure.h")
        way = block(pure, "inline void NoteMemberWay(", "// The next approach hop along a path")
        self.assertIn("!p.valid || !p.calculated || DungeonRun::NavPathIsFallback(p.shortcut, p.notUsingPath)", way)
        self.assertIn("known = true;", way)
        self.assertIn("DungeonRun::NavPathReaches(p.noPath, p.incomplete, p.shortcut, p.notUsingPath, p.endX, p.endY, p.endZ, x, y, z)", way)
        # Only the search's own exhausted corridor (a real corridor, no no-path bit, no far-from-mesh end) proves no route.
        self.assertIn("noWalk = p.routeExhausted && !p.noPath && !p.farFromPoly && p.lengthYd > 0.0f;", way)
        self.assertIn("bool& noWalk)", pure)
        self.assertIn("struct PathObs", pure)
        self.assertIn("bool calculated = false;", pure)
        self.assertIn("bool farFromPoly = false;", pure)
        self.assertIn("bool routeExhausted = false;", pure)

    def test_the_fall_needs_height_and_a_fresh_proven_read(self):
        policy = text("runtime/DungeonRunPolicy.h")
        fall = block(policy, "inline bool FellProven(", "inline bool FellRecovered(")
        self.assertIn("m.dz < -kFellThroughDzYd", fall)
        self.assertIn("m.pathLeadNoWalk", fall)
        self.assertIn("!m.pathToLead", fall)
        self.assertIn("m.pathLeadAgeMs <= kFellWayFreshMs", fall)
        self.assertIn("FellOnLeadCopy(m)", fall)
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
        self.assertIn("bool const fell = FellProven(*m) && !OnPlannedWalk(r, it->first);", handoff)
        self.assertIn("r.regroup || fell", handoff)
        for gate in ("f.players.empty()", "!f.raid.on", "f.reviveRouteReturn"):
            self.assertIn(gate, handoff)
        # The far bring's own gates still decide the teleport itself (never a new dispatch here), and the fall source
        # goes with the queue entry.
        self.assertIn("r.farBringDue.insert(it->first);", handoff)
        self.assertIn("r.farBringFell.insert(it->first);", handoff)

    def test_an_unknown_read_at_expiry_keeps_the_walk_pending(self):
        policy = text("runtime/DungeonRunPolicy.h")
        handoff = block(policy, "// dispatch gate holds it while a slot is unread.",
            "it = r.summonWalks.erase(it);")
        # The walk is kept while the read is unknown and the handoff's party gates allow one, bounded by the grace.
        self.assertIn("!FellRecovered(*m)", handoff)
        self.assertIn("r.summonFallPendingMs.emplace(it->first, r.runMs).first->second + kFellWayGraceMs > r.runMs", handoff)
        self.assertIn("++it;", handoff)
        run = block(policy, "std::unordered_map<std::string, std::uint64_t> summonFallPendingMs;",
            "std::unordered_set<std::string> farBringFell;")
        self.assertIn("summonFallPendingMs", run)
        # The clock goes with the walks everywhere they do.
        self.assertEqual(policy.count("r.summonWalks.clear();\n    r.summonFallPendingMs.clear();"), 3)
        self.assertEqual(policy.count("        r.summonWalks.clear();\n        r.summonFallPendingMs.clear();"), 1)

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
        # And the teleport itself needs this tick's proof, through the one predicate, never missing evidence.
        self.assertIn("if (r.farBringFell.count(m.name) && !FellProven(m))", tick)
        run = block(policy, "std::unordered_set<std::string> farBringDue;", "std::unordered_set<std::string> farBringUnreachable;")
        self.assertIn("std::unordered_set<std::string> farBringFell;", run)


if __name__ == "__main__":
    unittest.main()
