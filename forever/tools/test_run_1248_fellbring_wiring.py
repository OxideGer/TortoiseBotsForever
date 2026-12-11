"""Wiring pins for TBF #1248 item 2: a member fallen through the floor is brought by the far bring.

The run leader hands a summon-turned walk that made no way to the far bring (`bring`) outside a regroup only for a
member more than `kFellThroughDzYd` below the lead bot whose own way back was read fresh and PROVED a fall. Height alone
is no fall, and neither is a long path: the glue reads the member's own way back at most once per `kFellWayReadMs` (again
at once when either end moved `kFellWayMoveYd`, or the map or copy changed) and stores WHICH KIND of answer it was
(`DungeonRun::NavWay`): the core's PathGenerator decides only whether a route reaches the lead bot (`reaches`), and
everything it does not reach is put to the host's own Detour probe (`navprobe::ProbeRoute`, TbRunNavProbe.cpp), which
names every way its answer can fall short (no mesh, a missing tile, a lead bot off the mesh, a failed call, a node or
buffer limit). `fx::ClassifyMemberWay` maps the two to a NavWay and reads no NOPATH/INCOMPLETE bit and no reason text.
Exactly two kinds are a proof, `CompleteNoPath` (the search ran to the end of its open list) and `MemberOffMesh` (its
tile loaded, no polygon within the walkable box), and `DungeonRun::FellTeleportAuthorized` is the one pure decision
that says so.

A stalled walk whose way back has no proof yet is kept as a bounded pending route check (`Run::summonFallPendingMs`,
`kFellWayGraceMs`), so the next read can prove the fall or find the ramp instead of the recovery being dropped.

The queue entry remembers its source (`Run::farBringFell`): the dispatch can be held (an unread member slot, a lead bot
in a fight), and `FarBringTick` revalidates the fall before the teleport through the single predicate `FellProven`. It
dispatches only on a fresh proof, clears the entry only on positive evidence (recovered, or gone from the party for
good), and keeps it while the member or its read is temporarily unreadable (`FellRecovered`, `MemberInRoster`);
`FarBringPending` waits for it too.

`tools/test_dungeon_run_policy.cpp` proves the pure half: `TestMemberWayReadProofTable` (every core answer kind times every
probe answer), `TestFellProvenTable` (every NavWay kind times copy, height and age), `TestFellThroughOnlyAProofIsBrought`
(every kind through the real handoff and dispatch), `TestFloodClassifyTable` (a piece reaching an unloaded tile), `TestWayCacheTable` (a transport drops the cached read), `TestCombineNavPairsTable` (every pair result x dropped endpoint polygon x pair count), `TestFellThroughTruncatedWayBackIsNoFall`,
`TestFellThroughMemberIsBroughtOutsideARegroup`, `TestFellThroughHandoffRevalidatedBeforeTheBring`,
`TestFellThroughUnknownReadAtExpiryStaysPending` (the bounded pending route check: unknown at expiry, then a proof or a
walk, and the grace's end) and `TestFellThroughUnreadWayBackIsBounded`.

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
        # One read a member, cached: the same cadence the other per-bot reads use ...
        self.assertIn("MemberWayRead& read = c.state->memberWay[bot->GetGUID()];", read)
        self.assertIn("cache.ageMs = c.nowMs >= read.atMs ? c.nowMs - read.atMs : 0;", read)
        # ... and again at once when either end moved enough or the member changed map or copy, so the answer is of where
        # the member stands now.
        self.assertIn("ai::PlanDistance(read.botX, read.botY, read.botZ, botX, botY, botZ) > DungeonRun::kFellWayMoveYd", read)
        self.assertIn("ai::PlanDistance(read.leadX, read.leadY, read.leadZ, leadX, leadY, leadZ) > DungeonRun::kFellWayMoveYd", read)
        self.assertIn("cache.mapChanged = read.mapId != bot->GetMapId();", read)
        self.assertIn("cache.copyChanged = read.instanceId != bot->GetInstanceId();", read)
        # A member or lead bot aboard a transport stands on no mesh and moves: checked before the cache is reused, it holds
        # no read and drops the stored one.
        self.assertIn("cache.botAboard = bot->GetTransport() != nullptr;", read)
        self.assertIn("cache.leadAboard = lead->GetTransport() != nullptr;", read)
        self.assertIn("switch (fx::DecideWayCache(cache))", read)
        self.assertIn("case fx::WayCache::Aboard:", read)
        self.assertIn("read = MemberWayRead();", read)
        # The core's path decides only whether a route reaches; the rest goes to the host's own probe, and the pure
        # classifier names the answer. No read of the core's bits or text decides a fall.
        self.assertIn("QueryPath(c, bot, leadX, leadY, leadZ)", read)
        self.assertIn("navprobe::ProbeRoute(bot->GetMapId(), bot->GetInstanceId(), botX, botY, botZ, leadX, leadY, leadZ)", read)
        self.assertIn("read.kind = fx::ClassifyMemberWay(p, probe, leadX, leadY, leadZ, read.pathLenYd);", read)
        self.assertIn("m.pathToLead = read.kind == DungeonRun::NavWay::Reaches;", read)
        self.assertIn("m.pathLeadKind = read.kind;", read)
        self.assertIn("m.pathLeadAgeMs = c.nowMs >= read.atMs ? c.nowMs - read.atMs : 0;", read)
        self.assertNotIn("PathIncompleteReason", facts)
        self.assertNotIn("routeExhausted", facts)
        query = block(facts, "fx::PathObs QueryPath(", "// ---- a member's own way back")
        self.assertIn("out.calculated = PathCalculateCompat(path, x, y, z, false);", query)

    def test_the_classifier_reads_no_core_bit_as_a_fall(self):
        pure = text("forever/src/host/run/TbRunFactsPure.h")
        way = block(pure, "inline DungeonRun::NavWay ClassifyMemberWay(", "// The next approach hop along a path")
        self.assertIn("!p.valid", way)
        self.assertIn("!p.calculated", way)
        self.assertIn("DungeonRun::NavPathIsFallback(p.shortcut, p.notUsingPath)", way)
        self.assertIn("DungeonRun::NavPathReaches(p.noPath, p.incomplete, p.shortcut, p.notUsingPath, p.endX, p.endY, p.endZ, x, y, z)", way)
        # A proof comes only from the probe's two positive answers; the core's NOPATH/INCOMPLETE are never read for it.
        self.assertIn("case NavProbe::Exhausted:\n            return DungeonRun::NavWay::CompleteNoPath;", way)
        self.assertIn("case NavProbe::MemberOffMesh:\n            return DungeonRun::NavWay::MemberOffMesh;", way)
        self.assertEqual(way.count("DungeonRun::NavWay::CompleteNoPath"), 1)
        self.assertEqual(way.count("DungeonRun::NavWay::MemberOffMesh"), 1)
        self.assertNotIn("p.noPath ?", way)
        self.assertNotIn("routeExhausted", pure)
        self.assertNotIn("farFromPoly", pure)

    def test_the_probe_names_every_limit_it_can_hit(self):
        probe = text("forever/src/host/run/TbRunNavProbe.cpp")
        self.assertIn("MMAP::ScopedThreadNavMeshQuery threadQuery;", probe)
        self.assertIn("MMAP::NavMeshReadLock lock;", probe)
        self.assertIn("query.init(mesh, kProbeMaxNodes)", probe)
        self.assertIn("filter.setIncludeFlags(kAllFlags);", probe)
        # The flood: every link followed, a border edge into a tile that is not loaded and an unlinked off-mesh end are
        # named, and a piece over the cap is a limit.
        self.assertIn("poly->neis[j] & DT_EXT_LINK", probe)
        self.assertIn("mesh.getTileAt(tile->header->x + dx, tile->header->y + dy, 0)", probe)
        self.assertIn("obs.unloadedEdge = true;", probe)
        self.assertIn("obs.capHit = true;", probe)
        self.assertIn("facts::ClassifyFlood(per)", probe)
        self.assertNotIn("findPath", probe)
        # The probe never decides "no route" itself: the pure combiner does, and it refuses it whenever an endpoint polygon
        # was dropped (buffer overflow, the candidate cap, an unreadable polygon) or a pair never ran.
        self.assertNotIn("NavProbe::Exhausted", probe)
        self.assertIn("return facts::CombineNavPairs(memberPolys.complete, leadPolys.complete,", probe)
        self.assertIn("out.complete = false;", probe)
        self.assertIn("DT_BUFFER_TOO_SMALL) || polyCount >= kProbeQueryPolys", probe)
        self.assertIn("polygons past the cap are never searched from", probe)
        self.assertIn("memberPolys.complete ? facts::NavProbe::MemberOffMesh : facts::NavProbe::Failed", probe)
        pure = text("forever/src/host/run/TbRunFactsPure.h")
        combine = block(pure, "inline NavProbe CombineNavPairs(", "// A member's own way back from one query")
        self.assertEqual(combine.count("return NavProbe::Exhausted;"), 1)
        self.assertIn("!memberComplete || !leadComplete", combine)
        self.assertIn("pairs.size() != memberCandidates * leadCandidates", combine)

    def test_the_fall_needs_height_and_a_fresh_proven_read(self):
        policy = text("runtime/DungeonRunPolicy.h")
        fall = block(policy, "inline bool FellProven(", "// Positive evidence that a member queued")
        self.assertIn("FellTeleportAuthorized(FellFactsOf(m))", fall)
        pure = block(policy, "inline bool FellTeleportAuthorized(", "inline bool FellProven(")
        self.assertIn("!(s.dz < -kFellThroughDzYd)", pure)
        self.assertIn("s.wayAgeMs > kFellWayFreshMs", pure)
        self.assertIn("case NavWay::CompleteNoPath:\n        case NavWay::MemberOffMesh:\n            return true;", pure)
        self.assertEqual(pure.count("return true;"), 1)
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
