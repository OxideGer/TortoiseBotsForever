#!/usr/bin/env python3
"""Wiring pins for the "Cast" bot_events row (AiPlayerbot.CastEvents).

The cast path cannot run here (no server), so these tests pin what the live proof depends on:
1. A cast the core accepted is counted in the unit overload and the ground overload of PlayerbotAI::CastSpell, after the
   prepare() result was checked and behind the config switch, never before it.
2. The tick closes a window for a bot that stopped casting.
3. The key is read with the code default the shipped config states, and the row carries the documented columns.
4. The pure counting checks (tools/test_cast_event_policy.cpp) build and pass.
"""
import re
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
AI = ROOT / "ai" / "playerbot"
POLICY_TEST = ROOT / "tools" / "test_cast_event_policy.cpp"


def text(path):
    return Path(path).read_text()


class CastEventWiringTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.spells = text(AI / "PlayerbotAISpells.cpp")

    def test_unit_overload_counts_after_prepare_accepts(self):
        i = self.spells.index("SpellCastResult spellSuccess = spell->prepare(targets);")
        refused = self.spells.index("if (spellSuccess != SPELL_CAST_OK)", i)
        note = self.spells.index("NoteCastEvent(spellId,", i)
        self.assertGreater(note, refused)
        self.assertLess(note, self.spells.index("PlayAttackEmote(6);", i))
        window = self.spells[self.spells.rindex("if (sPlayerbotAIConfig.castEvents)", 0, note):note]
        self.assertIn("castEvents", window)
        self.assertIn("TargetKind::Self", self.spells[note:note + 200])

    def test_ground_overload_counts_after_prepare_accepts(self):
        i = self.spells.index("SpellCastResult coordPrep = spell->prepare(targets);")
        refused = self.spells.index("if (coordPrep != SPELL_CAST_OK)", i)
        note = self.spells.index("NoteCastEvent(spellId, castevent::TargetKind::Ground)", i)
        self.assertGreater(note, refused)
        self.assertIn("castEvents", self.spells[self.spells.rindex("if (", 0, note):note])

    def test_no_other_count_site_in_the_cast_overloads(self):
        self.assertEqual(self.spells.count("NoteCastEvent(spellId,"), 2)

    def test_tick_runs_each_bot_update(self):
        ai = text(AI / "PlayerbotAI.cpp")
        body = ai[ai.index("void PlayerbotAI::UpdateAIInternal"):]
        self.assertIn("TickCastEvents();", body[:body.index("\n}\n")])

    def test_row_columns(self):
        i = self.spells.index("void PlayerbotAI::WriteCastRows")
        body = self.spells[i:]
        self.assertIn('logEvent(this, "Cast"', body)
        for token in ('"rank="', '" target="', '" combat="', '"role="', '" spec="', '"count="'):
            self.assertIn(token, body)

    def test_key_default_matches_shipped_config(self):
        cfg = text(AI / "PlayerbotAIConfig.cpp")
        self.assertIn('GetBoolDefault("AiPlayerbot.CastEvents", false)', cfg)
        self.assertIn('GetIntDefault("AiPlayerbot.CastEventWindowSeconds", 60)', cfg)
        dist = text(ROOT / "forever" / "conf" / "aiplayerbot.conf.dist")
        self.assertRegex(dist, r"(?m)^AiPlayerbot\.CastEvents = 0$")
        self.assertRegex(dist, r"(?m)^AiPlayerbot\.CastEventWindowSeconds = 60$")

    @unittest.skipUnless(shutil.which("g++"), "g++ unavailable")
    def test_policy_checks_build_and_pass(self):
        with tempfile.TemporaryDirectory() as tmp:
            binary = Path(tmp) / "test_cast_event_policy"
            build = subprocess.run(["g++", "-std=c++17", "-Wall", "-Wextra", "-I", str(ROOT), str(POLICY_TEST), "-o", str(binary)],
                                   capture_output=True, text=True)
            self.assertEqual(build.returncode, 0, build.stderr)
            run = subprocess.run([str(binary)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
            self.assertIn("test_cast_event_policy: all checks passed", run.stdout)


if __name__ == "__main__":
    unittest.main()
