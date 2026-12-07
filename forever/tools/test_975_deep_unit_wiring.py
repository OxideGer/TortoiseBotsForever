#!/usr/bin/env python3
"""Wiring pins for #975: a deep unit is let go only while it cannot reach the party (UnitFact::reachesTarget).

The rules are pure (runtime/DungeonRunPolicy.h UnitDeepUnderWater, forever/src/host/run/TbRunFactsPure.h HurtLog / UnitReachesTarget,
tools/test_dungeon_run_policy.cpp). These checks pin that the damage hooks feed the hurt log, that the engaged read asks it, and that the
log is behind one lock (the hooks run on map threads).

Run: python3 -m unittest forever/tools/test_975_deep_unit_wiring.py
"""
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
SRC = ROOT / "forever" / "src"


def read(rel):
    return (SRC / rel).read_text(encoding="utf-8")


class DeepUnitWiring(unittest.TestCase):
    def test_both_damage_hooks_note_the_hurt_log(self):
        feed = read("host/TbHostBehaviourFeed.cpp")
        self.assertEqual(feed.count("TortoiseBots::run::hurtlog::Note(GuidKeyCompat(attacker->GetGUID()), GameTime::GetGameTimeMS());"), 1)
        # The general damage hook (melee, ranged, instants) goes through NoteDamager, the spell hook through NoteHurtParty.
        self.assertLess(feed.index("void NoteDamager(Unit* victim, Unit* attacker)"), feed.index("    NoteHurtParty(victim, attacker);"))
        scripts = read("TbScripts.cpp")
        self.assertEqual(scripts.count("tbhost::botai::NoteHurtParty(victim, attacker);"), 1)
        self.assertEqual(scripts.count("tbhost::botai::NoteDamager(victim, attacker);"), 1)

    def test_engaged_read_asks_the_log_and_reads_every_current_spell(self):
        facts = read("host/run/TbRunFacts.cpp")
        self.assertIn("run::hurtlog::Within(GuidKeyCompat(other->GetGUID()), GameTime::GetGameTimeMS())", facts)
        self.assertIn("{CURRENT_GENERIC_SPELL, CURRENT_CHANNELED_SPELL, CURRENT_AUTOREPEAT_SPELL}", facts)
        self.assertIn("e.reachesTarget = fx::UnitReachesTarget(inMeleeReach, castsAtParty,", facts)

    def test_the_log_is_guarded_for_map_threads(self):
        wrapper = read("host/run/TbRunHurtLog.cpp")
        self.assertEqual(wrapper.count("std::lock_guard<std::mutex> lock(LogMutex());"), 2)
        # No production file reaches the unlocked log around the wrapper.
        for path in sorted(SRC.rglob("*")):
            if path.suffix not in (".cpp", ".h") or path.name in ("TbRunFactsPure.h", "TbRunHurtLog.cpp"):
                continue
            self.assertNotIn("facts::HurtLog", path.read_text(encoding="utf-8"), f"{path} reaches the unlocked log")


if __name__ == "__main__":
    unittest.main()
