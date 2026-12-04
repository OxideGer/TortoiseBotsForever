"""Wiring checks for #809 (run observability): the glue that no standalone test can run.

The pure rules (death text, the cause table, the wipe rule, the left text) are proved by forever/tools/test_run_observe.cpp. This file
pins that the host calls them: the killing blow is recorded from the unit script's death hook (TbHostBehaviourFeed.cpp), the run tick
takes the cause once per death (TbRun.cpp NoteDeath), a member out of the world is written as left and is not a death, and the wipe
uses the party rule.

Run: python3 -m unittest forever/tools/test_run_observe_wiring.py  (from the repo root)
"""
import pathlib
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]


def read(rel):
    return (ROOT / rel).read_text(encoding="utf-8")


class RunObserveWiring(unittest.TestCase):
    def test_feed_records_the_killer_from_the_death_hook(self):
        feed = read("forever/src/host/TbHostBehaviourFeed.cpp")
        self.assertEqual(feed.count("TortoiseBots::run::RecordDeathCause(GuidKeyCompat(victim->GetGUID()), std::move(cause));"), 1)
        self.assertEqual(feed.count("cause.killerGuid = GuidTextCompat(killer->GetGUID());"), 1)
        self.assertIn("ai->GetLastKiller()", feed)

    def test_unit_script_still_calls_the_feed_before_the_death_is_handled(self):
        scripts = read("forever/src/TbScripts.cpp")
        self.assertEqual(scripts.count("tbhost::botai::NoteKiller(victim, killer);"), 1)
        self.assertLess(scripts.index("tbhost::botai::NoteKiller(victim, killer);"),
                        scripts.index("TortoiseBots::cmd::NoteDeath(victim->ToPlayer());"))

    def test_tick_takes_the_cause_once_per_death(self):
        run = read("forever/src/host/run/TbRun.cpp")
        self.assertEqual(run.count("run::TakeDeathCause(GuidKeyCompat(fallen->GetGUID()), nowMs, cause);"), 1)
        self.assertEqual(run.count("NoteDeath(rec, nowMs, current, name);"), 1)
        self.assertIn('NoteWithUnit(rec, nowMs, "death", step, unit,', run)

    def test_absent_members_are_left_not_dead(self):
        run = read("forever/src/host/run/TbRun.cpp")
        self.assertIn('Note(rec, nowMs, "left", current, run::LeftWorldText(name));', run)
        self.assertIn("if (!absent.count(name))\n            dead.insert(name);", run)
        self.assertIn("rec.seenAbsent = std::move(absent);", run)
        self.assertIn("std::set<std::string> seenAbsent;", read("forever/src/host/run/TbRun.h"))

    def test_wipe_uses_the_party_rule(self):
        run = read("forever/src/host/run/TbRun.cpp")
        self.assertIn("bool const wipe = run::PartyWiped(uint32(f->total), uint32(f->absentNames.size()), uint32(f->alive));", run)
        self.assertNotIn("bool const wipe = f->total > 0 && f->alive == 0;", run)

    def test_events_ring_holds_at_least_200_rows(self):
        header = read("forever/src/host/run/TbRun.h")
        self.assertIn("constexpr size_t kEventRing = 1024;", header)


if __name__ == "__main__":
    unittest.main()
