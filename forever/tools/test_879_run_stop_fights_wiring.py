#!/usr/bin/env python3
"""Wiring pins for TBF #879: after `.tb run stop` the bots let go of the fights nobody is having with them.

The host tick needs a live server, so the glue is pinned in the source; the rules themselves (which fight a stop drops, how many passes)
are behaviour-tested by forever/tools/test_run_stop_policy.cpp, compiled and run here too.

  1 a run that stops or ends takes its own skull and the attack targets its orders committed off every member at once
  2 the stop's combat drop is bots-only and only for a member no unit attacks; a member something attacks keeps its fight
  3 the drops are bounded (the stop's pass and one re-check) and driven before the release reads the party's combat
  4 `.tb tele` refused in combat names the unit the bot is fighting (entry and guid)
"""
import re
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
SRC = ROOT / "forever" / "src"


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


class TheRunTakesItsMarksWithIt(unittest.TestCase):
    def test_the_marks_and_the_committed_attack_targets_go(self):
        run = text("host/run/TbRun.cpp")
        clear = function_body(run, r"void ClearRunMarks\(RunRec& rec\)\s*\{")
        for mark in ("rec.run.focusIconClear", "rec.run.focusIconGuid", "rec.run.prevFocusIconGuid"):
            self.assertIn(mark, clear)
        self.assertIn("DropFocusMark(rec, handle)", clear)
        self.assertIn("ClearRunTargets(InWorld(guid))", clear)

        targets = function_body(run, r"void ClearRunTargets\(Player\* bot\)\s*\{")
        self.assertIn('"attack target"', targets)
        self.assertIn('"explicit attack target"', targets)
        self.assertIn('"automated attack target"', targets)
        self.assertIn('"current target"', targets)
        self.assertIn('"rti target"', targets)
        self.assertIn("target->Set(nullptr)", targets)

    def test_finish_clears_the_marks_and_ends_the_run_pull(self):
        run = text("host/run/TbRun.cpp")
        body = function_body(
            run, r"uint32 Finish\(RunRec& rec, uint32 nowMs, bool stopped, std::string const& why, bool deferRelease = false\)\s*\{")
        self.assertIn("ClearRunMarks(rec)", body)
        # a stop ends the run's own pull, not only its queued orders
        self.assertIn("CancelRunWork(rec, true)", body)
        # the combat drop belongs to the deferred branch: a quiet stop is released in the same call
        deferred = body.index("if (deferRelease)")
        self.assertGreater(body.index("ApplyStopCombatDrops(rec, nowMs)"), deferred)
        self.assertLess(body.index("ApplyStopCombatDrops(rec, nowMs)"), body.index("else\n        stayed = ReleaseParty"))


class TheStopDropsOnlyUnattackedFights(unittest.TestCase):
    def test_bots_only_and_only_without_attackers(self):
        run = text("host/run/TbRun.cpp")
        body = function_body(run, r"void ApplyStopCombatDrops\(RunRec& rec, uint32 nowMs\)\s*\{")
        self.assertIn("BotMgr::Instance().IsBot(guid)", body)
        self.assertIn("!bot->getAttackers().empty()", body)
        self.assertIn("!pet->getAttackers().empty()", body)
        self.assertIn("stoppolicy::DropsStopFight(fight)", body)
        self.assertIn("bot->CombatStopWithPets(false)", body)
        self.assertIn("ClearRunTargets(bot)", body)

    def test_the_recheck_is_bounded_and_driven_before_the_release(self):
        run = text("host/run/TbRun.cpp")
        body = function_body(run, r"void ApplyStopCombatDrops\(RunRec& rec, uint32 nowMs\)\s*\{")
        self.assertIn("stoppolicy::kStopDropPasses", body)
        self.assertIn("stoppolicy::kStopDropRecheckMs", body)
        update = function_body(run, r"void Update\(uint32 diffMs\)\s*\{")
        self.assertIn("stoppolicy::StopDropDue", update)
        # the drop pass runs before the release reads the party's combat, so the same tick can release it
        self.assertLess(update.index("ApplyStopCombatDrops(*rec, nowMs)"), update.index("stoppolicy::DecideRelease"))
        header = text("host/run/TbRun.h")
        self.assertIn("uint8 stopDropPasses", header)
        self.assertIn("uint32 stopDropNextMs", header)
        self.assertIn("stoppolicy::kStopDropPasses", header)


class TheTeleRefusalNamesTheFight(unittest.TestCase):
    def test_the_in_combat_refusal_names_the_unit(self):
        h4 = text("host/TbH4.cpp")
        body = function_body(h4, r"std::string CombatWithText\(Player\* bot\)\s*\{")
        self.assertIn("GetVictim()", body)
        self.assertIn("getAttackers()", body)
        self.assertIn("GetEntry()", body)
        self.assertIn("GetGUID().ToString()", body)
        tele = function_body(h4, r"bool HandleTele\(ChatHandler\* handler, Trinity::ChatCommands::Tail tail\)\s*\{")
        self.assertIn('code = "in-combat", text = CombatWithText(bot);', tele)


class ThePurePolicyRuns(unittest.TestCase):
    def test_the_stop_policy_test_builds_and_passes(self):
        if shutil.which("g++") is None:
            self.skipTest("no g++")
        build = Path(tempfile.mkdtemp(prefix="run-stop-fights-"))
        binary = build / "test_run_stop_policy"
        source = ROOT / "forever" / "tools" / "test_run_stop_policy.cpp"
        built = subprocess.run(["g++", "-std=c++17", "-O1", "-Wall", "-Wextra", "-I", str(ROOT), str(source), "-o", str(binary)],
                               capture_output=True, text=True, timeout=180)
        self.assertEqual(built.returncode, 0, "did not compile:\n%s%s" % (built.stdout, built.stderr))
        ran = subprocess.run([str(binary)], capture_output=True, text=True, timeout=120)
        self.assertEqual(ran.returncode, 0, "failed:\n%s%s" % (ran.stdout, ran.stderr))
        self.assertIn("RESULT: PASS", ran.stdout)


if __name__ == "__main__":
    unittest.main()
