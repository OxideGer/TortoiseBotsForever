"""Wiring pin for the wait_clear walker pull (#1043 f3, Maraudon orange).

A wait that holds only on its pull row's returning walker pulls it from where the party waits (WaitWalkerToPull, a hop
PullUnit(..., hop = true)) instead of sitting to its timeout. The policy's decision rests on the facts the glue fills in
WaitClearSpawns: the walker's sight (IsWithinLOSInMapCompat) and the count of other living hostiles beside it
(kWaitWalkerPackYd). This pins both reads to that function's body.

Run: python3 -m unittest forever/tools/test_wait_clear_walker_pull_wiring.py
"""
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent


class WaitClearWalkerPullIsRead(unittest.TestCase):
    def test_the_glue_reads_the_walkers_sight_and_its_hostiles_beside_it(self):
        facts = (ROOT / "forever" / "src" / "host" / "run" / "TbRunFacts.cpp").read_text()
        at = facts.index("bool WaitClearSpawns(")
        body = facts[at:facts.index("bool LeadSees(", at)]
        self.assertIn("IsWithinLOSInMapCompat(", body)
        self.assertIn("kWaitWalkerPackYd", body)

    def test_the_policy_pulls_only_a_holding_walker_in_reach(self):
        policy = (ROOT / "runtime" / "DungeonRunPolicy.h").read_text()
        at = policy.index("inline const PackSpawnFact* WaitWalkerToPull(")
        body = policy[at:policy.index("inline UnitFact WaitWalkerUnit(", at)]
        self.assertIn("WaitClearSpawnHolds(r, w)", body)
        self.assertIn("kWaitWalkerPullYd", body)


class WalkerPullFiresOnlyOnItsDecision(unittest.TestCase):
    def test_the_hop_pull_is_sent_only_on_a_fire_decision_that_read_the_area_this_tick(self):
        policy = (ROOT / "runtime" / "DungeonRunPolicy.h").read_text()
        at = policy.index("WalkerPullDecision const d = WalkerPullDecide(in);")
        block = policy[at:policy.index("if (nearCount == 0 && spawnLeft == 0)\n                NextStep(r, \"no hostile left", at)]
        # The decision's area read is this tick's own count and combat flag.
        before = policy[policy.rindex("WalkerPullIn in;", 0, at):at]
        self.assertIn("in.waitSafe = nearCount == 0 && !f.anyInCombat;", before)
        # The one PullUnit call of the walker pull sits under the Fire decision.
        self.assertEqual(block.count("PullUnit(r, f, u, order, nullptr, false, dt, true)"), 1)
        self.assertLess(block.index("d.act == WalkerPullAct::Fire)\n                    {"),
                        block.index("PullUnit(r, f, u, order"))
        # Abort and Pause end the attempt and take the wait's phase back.
        self.assertIn("d.act == WalkerPullAct::Abort || d.act == WalkerPullAct::Pause", block)
        self.assertIn("EnterPhase(r, Phase::Wait);", block)


if __name__ == "__main__":
    unittest.main()
