"""Wiring pins for the test-setup command `.tb run prekill <leader> <plan> before <N>`.

The command lives in the one `.tb run` handler (forever/src/host/run/TbRunCommands.cpp). This proves, by reading
the sources, that (1) the verb is registered through the GM-only `.tb run` command and asks the console or an
administrator account on top of it, (2) its words are parsed as `<leader> <plan> before <N>` and a bad one is
refused before anything is read, (3) it refuses while ANY dungeon run is active, before the map or the plan check
is read, (4) it works on the leader's own map instance through the plan check the run uses, (5) the killed spawns
are exactly the unit rows of the pull/boss steps before the start step, minus every spawn a row at or after it
lists, read from those raw rows and their positions (TbPlanMatch.h SelectPrekillTargets) and nothing is expanded
from the pack data, (6) a creature in combat is skipped and counted as `skipped (in combat)`, (7) it kills through
the victim-as-killer form of Unit::Kill, which pays no tapper (no loot, XP, reputation or honor), and (8) both
manuals carry the entry, marked test setup and administrator only. The pure selection runs here too, from
tools/test_forever_plan_match.cpp.

Run: python3 -m unittest forever/tools/test_run_prekill_wiring.py
"""
import pathlib
import shutil
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]


def text(rel):
    return (ROOT / rel).read_text()


def prekill_body():
    cpp = text("forever/src/host/run/TbRunCommands.cpp")
    marker = "// ---- prekill (test setup)"
    assert marker in cpp, "the prekill section marker is gone"
    end = cpp.index("// ---- the verbs that name an existing run ----", cpp.index(marker))
    return cpp[cpp.index(marker):end]


class RunPrekillWiring(unittest.TestCase):
    def test_the_verb_runs_through_the_gm_only_run_command(self):
        scripts = text("forever/src/TbScripts.cpp")
        self.assertEqual(scripts.count('{ "run",    TortoiseBots::run::HandleRun'), 1)
        line = next(l for l in scripts.splitlines() if '{ "run",    TortoiseBots::run::HandleRun' in l)
        self.assertIn("rbac::RBAC_PERM_COMMAND_GM", line)
        self.assertIn("Console::Yes", line)
        cpp = text("forever/src/host/run/TbRunCommands.cpp")
        # The verb is one of the handler's own words: it is not a second command with a weaker permission.
        self.assertIn('verb != "prekill"', cpp)
        self.assertIn('Lower(args.w[3]) != "before"', cpp)
        self.assertIn('".tb run prekill <leader> <plan> before <N>"', cpp)

    def test_any_active_run_is_refused_before_the_instance_is_touched(self):
        body = prekill_body()
        # The rule is the whole run table, not one leader: a test setup waits for every run to end.
        self.assertIn("for (RunRec const* rec : All())", body)
        self.assertIn("if (!Ended(*rec))", body)
        self.assertIn('"prekill: refused, a run is active"', body)
        self.assertIn('"already-running"', body)
        # The refusal stands before the map and the plan check are read: a running tick owns the packs.
        self.assertLess(body.index('"prekill: refused, a run is active"'), body.index("CheckPlanOnMap("))

    def test_the_selection_kills_only_the_listed_earlier_rows(self):
        body = prekill_body()
        self.assertIn("SelectPrekillTargets(*plan, units, *held, spawnsOf, prekillBefore)", body)
        self.assertIn("selection.targets", body)
        # No formation or pack-data walk: a member without a unit row stays alive (the start point's hot start is checked).
        for gone in ("GetFormation()", "GetLeaderSpawnId()", "while (grew)"):
            self.assertNotIn(gone, body)
        # The later rows' claims are the spawns of those rows' own entries on this map, at the rows' positions.
        self.assertIn("SpawnsOfEntryOnMap(map, entry)", body)
        match = text("forever/src/host/run/TbPlanMatch.h")
        start = match.index("inline PrekillSelection SelectPrekillTargets(")
        fn = match[start:match.index("\n}\n", start)]
        # The rows are the earlier-selected ones, and a spawn a later row lists is kept, not killed.
        self.assertIn("PrekillUnitRows(plan, units, beforeStep)", fn)
        self.assertIn("PrekillProtectedSpawns(plan, units, spawnsOf, beforeStep)", fn)
        self.assertIn("later.count(unit->spawnId)", fn)
        self.assertIn("out.kept.insert(unit->spawnId)", fn)
        self.assertIn("out.targets.push_back(", fn)
        # A row the one-to-one check could not bind exactly is counted, never guessed at.
        self.assertIn("unit->result != UnitResult::Matched", fn)
        sel = match.index("inline std::set<std::uint32_t> PrekillProtectedSpawns(")
        later = match[sel:match.index("\n}\n", sel)]
        self.assertIn("i = beforeStep; i < plan.steps.size()", later)
        # Straight from the raw rows and their positions: the check binds a spawn two rows list to one of them, so a later
        # row the check leaves missing would not protect it.
        self.assertIn("spawnsOf(row.entry)", later)
        self.assertIn("<= kMatchYd", later)
        self.assertIn("spawn.spawnId", later)
        self.assertNotIn("check.units", later)
        self.assertNotIn("UnitResult::Matched", later)

    def test_prekill_is_administrator_only(self):
        cpp = text("forever/src/host/run/TbRunCommands.cpp")
        gate = "handler->GetSession()->GetSecurity() < SEC_ADMINISTRATOR"
        self.assertIn(gate, cpp)
        self.assertIn('"prekill: admin only"', cpp)
        # The refusal stands before the words are parsed, so no argument reaches a read, and the run verbs keep their GM command.
        self.assertLess(cpp.index(gate), cpp.index('Lower(args.w[3]) != "before"'))
        scripts = text("forever/src/TbScripts.cpp")
        line = next(l for l in scripts.splitlines() if '{ "run",    TortoiseBots::run::HandleRun' in l)
        self.assertIn("rbac::RBAC_PERM_COMMAND_GM", line)

    def test_a_raid_map_is_refused(self):
        body = prekill_body()
        # A raid's linked deaths and encounter state reach units no row lists (the Twin Emperors), so the kill loop is never
        # reached there; the refusal stands before the plan check and the selection.
        self.assertIn("map->IsRaid()", body)
        self.assertIn('"prekill: refused, raid maps are not supported"', body)
        self.assertLess(body.index("map->IsRaid()"), body.index("CheckPlanOnMap("))
        self.assertLess(body.index("map->IsRaid()"), body.index("SelectPrekillTargets(*plan"))

    def test_a_creature_in_combat_is_skipped_and_counted(self):
        body = prekill_body()
        # Whoever it fights: a fight in progress is not the test setup's to take.
        self.assertIn("if (creature->IsInCombat())", body)
        self.assertIn("++skippedCombat;", body)
        self.assertIn("skipped (in combat) %u", body)
        self.assertIn("uint32 killed = 0, alreadyDead = 0, skippedCombat = 0;", body)
        # The claim reads the earlier rounds took (tap list, threat list) are gone with the simpler rule.
        cpp = text("forever/src/host/run/TbRunCommands.cpp")
        self.assertNotIn("GetTapList()", cpp)
        self.assertNotIn("GetThreatManager()", cpp)
        self.assertNotIn("ClaimedByOutsidePlayer", cpp)

    def test_the_pure_selection_runs(self):
        # The selection is pure, so tools/test_forever_plan_match.cpp runs it: a wiring pin that only reads text cannot
        # see a wrong set.
        gxx = shutil.which("g++")
        if gxx is None:
            raise unittest.SkipTest("no g++")
        binary = pathlib.Path(tempfile.mkdtemp()) / "test_forever_plan_match"
        build = subprocess.run([gxx, "-std=c++17", "-Wall", "-Wextra", str(ROOT / "tools" / "test_forever_plan_match.cpp"),
            "-o", str(binary)], capture_output=True, text=True, timeout=600)
        self.assertEqual(build.returncode, 0, build.stderr)
        run = subprocess.run([str(binary)], capture_output=True, text=True, timeout=600)
        self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
        self.assertIn("test_forever_plan_match: ok", run.stdout)

    def test_it_reads_the_leaders_own_instance_through_the_plan_check(self):
        body = prekill_body()
        self.assertIn("leader->GetMap()", body)
        self.assertIn("CheckPlanOnMap(plan->name, map, false)", body)
        self.assertIn("UnitsOfPlan(plan->name)", body)
        # The unit table must have been read: an empty answer would report a kill the command never made.
        self.assertIn("LastStepUnitLoad().read", body)
        self.assertIn('"no-units"', body)

    def test_only_the_pull_and_boss_rows_before_the_start_are_collected(self):
        match = text("forever/src/host/run/TbPlanMatch.h")
        start = match.index("inline std::vector<StepUnit> PrekillUnitRows(")
        fn = match[start:match.index("\n}\n", start)]
        self.assertIn("i < plan.steps.size() && i < beforeStep", fn)
        self.assertIn("PlanStepKind::Pull", fn)
        self.assertIn("PlanStepKind::Boss", fn)

    def test_the_kill_pays_no_tapper(self):
        body = prekill_body()
        # attacker == victim: Unit::Kill's isRewardAllowed is false, so no loot, XP, reputation or honor.
        self.assertIn("Unit::Kill(creature, creature, false)", body)

    def test_both_manuals_carry_the_entry_marked_test_setup(self):
        commander = text("docs/play/commands/commander.md")
        self.assertIn(".tb run prekill <leader> <plan> before <N>", commander)
        self.assertIn("prekill: admin only", commander)
        self.assertIn("prekill: refused, raid maps are not supported", commander)
        self.assertIn("prekill: refused, a run is active", commander)
        self.assertIn("skipped (in combat)", commander)
        run_leader = text("docs/play/dungeon-run-leader.md")
        self.assertIn("prekill <leader> <plan> before <N>", run_leader)
        self.assertIn("prekill: admin only", run_leader)
        self.assertIn("prekill: refused, raid maps are not supported", run_leader)
        self.assertIn("prekill: refused, a run is active", run_leader)
        self.assertIn("skipped (in combat)", run_leader)
        self.assertIn("test setup", run_leader.lower())


if __name__ == "__main__":
    unittest.main()
