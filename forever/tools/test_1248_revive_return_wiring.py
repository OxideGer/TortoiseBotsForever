"""Wiring pins for #1248: after a wipe or a resume the party goes back to its last stand point before it rests and pulls.

tools/test_dungeon_run_policy.cpp proves the rules (TestLastReachedStandRowTable_1248, TestPullWipeOffStandTable_1248,
TestPullReturnToStandDueTable_1248, TestPlainPullWipeReturnsToTheStand_1248, TestResumeAtAPullReturnsToTheStand_1248,
TestStrandedTargetTable_1248, TestStrandedTakesTheLastStandRow_1248, TestOtherPartUsesTheLastStandRow_1248). These pins
keep the wiring a standalone policy test does not reach: the wipe regroup decides the stand return, the regroup's end
arms the same return for a resume, a released party may leave the entrance fight, and the stranded/other-part rescues
target the stand row.

Run: python3 -m unittest forever/tools/test_1248_revive_return_wiring.py
"""
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent


def text(rel):
    return (ROOT / rel).read_text()


class ReviveReturnWiring(unittest.TestCase):
    def test_the_wipe_regroup_decides_the_stand_return_for_a_pull_or_boss(self):
        policy = text("runtime/DungeonRunPolicy.h")
        self.assertIn("(standOwed || PullWipeOffStand(r, f, deathSpotKnown))", policy)
        self.assertNotIn("StandPullWipeOffStand(", policy)

    def test_the_regroups_end_arms_the_stand_return_for_a_resume(self):
        policy = text("runtime/DungeonRunPolicy.h")
        at = policy.index("        // A regroup that ends at a pull or boss row with the party off the stand before it")
        arm = policy[at:policy.index("bool const standRowReturn = wipeReturn && r.wipeReturnStandRow;", at)]
        self.assertIn("if (r.walkBackDue && !WipeReturnDecided(r) && PullReturnToStandDue(r, f))", arm)
        self.assertIn("r.wipeReturnDue = true;\n            r.wipeReturnOwed = true;\n            r.wipeReturnStandRow = true;", arm)
        # ... and the return is read after the arming, so the rescue below sees it.
        self.assertIn("bool const wipeReturn = WipeReturnDecided(r); // a wipe's or a resume's stand return",
                      policy)

    def test_a_released_near_wipe_return_leaves_the_entrance_fight(self):
        policy = text("runtime/DungeonRunPolicy.h")
        self.assertIn("bool const wipeReturnReleases = wipeReturnOwns && !WipeReturnKeepsBodies(r);", policy)
        start = policy.index("inline bool WipeReturnKeepsBodies(")
        body = policy[start:policy.index("inline bool PullReturnToStandDue(", start)]
        self.assertIn("return r.wipeReturnStandRow && StandPullPullRow(r);", body)
        graveyard = policy[policy.index("inline bool WipeGraveyardFight("):]
        graveyard = graveyard[:graveyard.index("for (const UnitFact& u : f.engagedUnits)")]
        self.assertIn("    if (WipeReturnKeepsBodies(r))\n        return false;", graveyard)

    def test_the_stranded_rescue_targets_the_stand_row(self):
        policy = text("runtime/DungeonRunPolicy.h")
        at = policy.index("if (IsPathRefusal(answer) && StrandedLead(r, answer))")
        body = policy[at:policy.index("RequestRescueScan(r, r.strandIdx);", at)]
        self.assertIn("r.strandIdx = StrandedTarget(r);", body)
        self.assertNotIn("r.strandIdx = r.walkBackIdx;", body)

    def test_the_other_part_rescue_starts_from_the_last_stand_row(self):
        policy = text("runtime/DungeonRunPolicy.h")
        at = policy.index("inline std::size_t OtherPartSafePoint(")
        body = policy[at:policy.index("inline OtherPartBlock OtherPartRescueWhyAs(", at)]
        self.assertIn("std::size_t last = LastReachedStandBefore(r, r.step);", body)
        self.assertIn("last = LastReachedOrStart(r);", body)


if __name__ == "__main__":
    unittest.main()
