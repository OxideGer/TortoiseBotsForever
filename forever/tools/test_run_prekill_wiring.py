"""Wiring pins for the test-setup command `.tb run prekill <leader> <plan> before <N>`.

The command lives in the one `.tb run` handler (forever/src/host/run/TbRunCommands.cpp). This proves, by reading
the sources, that (1) the verb is registered through the GM-only `.tb run` command, (2) its words are parsed as
`<leader> <plan> before <N>` and a bad one is refused before anything is read, (3) a run going in the leader's
instance is refused before the instance is touched, (4) it works on the leader's own map instance through the plan
check the run uses, (5) the collected rows are the pull/boss rows before the start step only (TbPlanMatch.h
PrekillUnitRows), (6) a spawn a row at or after the start step owns is never killed, whatever formation it shares
with a collected unit (TbPlanMatch.h PrekillProtectedSpawns; the formation expansion is the path into it), (7) a
creature a player outside the leader's party fights or has tapped is skipped and counted as `skipped (player)`
(TbRunPrekillPure.h ClaimantIsPlayer), (8) it kills through the victim-as-killer form of Unit::Kill, which pays no
tapper (no loot, XP, reputation or honor), and (9) both manuals carry the entry, marked test setup. The pure
selection (PrekillUnitRows, PrekillProtectedSpawns, ActiveRunInInstance, ClaimantIsPlayer) runs here too, from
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

    def test_a_run_in_the_leaders_instance_is_refused_before_the_instance_is_touched(self):
        body = prekill_body()
        # The typed name is not the test: any active run whose leader stands in the instance owns its packs.
        self.assertIn("for (RunRec const* rec : All())", body)
        self.assertIn("if (Ended(*rec))", body)
        self.assertIn("ObjectAccessor::FindPlayer(rec->leader)", body)
        self.assertIn("prekill::ActiveRunInInstance(runningHere, leader->GetMapId(), leader->GetInstanceId())", body)
        self.assertIn('"already-running"', body)
        # The refusal stands before the map and the plan check are read: a running tick owns the packs.
        self.assertLess(body.index('"already-running"'), body.index("CheckPlanOnMap("))

    def test_a_spawn_a_later_row_owns_is_never_killed(self):
        body = prekill_body()
        # Every spawn of a row at or after the start step, bound exactly as the rows are bound, is read before any target is chosen.
        self.assertIn("PrekillProtectedSpawns(*plan, units, *held, prekillBefore)", body)
        self.assertLess(body.index("PrekillProtectedSpawns("), body.index("PrekillUnitRows("))
        # The formation expansion is the path a later row's spawn comes in by: it is refused there, not killed and not followed.
        guard = "if (protectedSpawns.count(spawn.spawnId))"
        self.assertIn(guard, body)
        self.assertIn("keptForRun.insert(spawn.spawnId)", body)
        self.assertLess(body.index("PrekillUnitRows("), body.index(guard))
        match = text("forever/src/host/run/TbPlanMatch.h")
        start = match.index("inline std::set<std::uint32_t> PrekillProtectedSpawns(")
        fn = match[start:match.index("\n}\n", start)]
        self.assertIn("i = beforeStep; i < plan.steps.size()", fn)
        self.assertIn("UnitResult::Matched", fn)
        self.assertIn("unit.spawnId", fn)

    def test_a_player_claimed_creature_is_skipped_and_counted(self):
        body = prekill_body()
        self.assertIn("ClaimedByOutsidePlayer(creature, leader)", body)
        self.assertIn('"prekill: plan %s before step %u: killed %u of %u (not loaded %u, already dead %u, kept for the run %u, skipped (player) %u)"', body)
        self.assertIn("uint32 killed = 0, alreadyDead = 0, skippedPlayer = 0;", body)
        cpp = text("forever/src/host/run/TbRunCommands.cpp")
        helper = cpp[cpp.index("bool ClaimedByOutsidePlayer("):cpp.index("// The one-record reply")]
        # both claims the core keeps: the tap list (who may loot it) and the threat list (who is fighting it)
        self.assertIn("GetTapList()", helper)
        self.assertIn("GetThreatManager()", helper)
        self.assertIn("GetUnsortedThreatList()", helper)
        self.assertIn("GetCharmerOrOwnerPlayerOrPlayerItself()", helper)
        # a host bot of the leader's party is not "a player" here (TbRunPrekillPure.h)
        self.assertIn("prekill::ClaimantIsPlayer(", helper)
        self.assertIn("BotMgr::Instance().IsBot(", helper)
        pure = text("forever/src/host/run/TbRunPrekillPure.h")
        self.assertIn("return !isHostBot || !inLeaderParty;", pure)

    def test_the_pure_selection_runs(self):
        # The rules above are pure, so tools/test_forever_plan_match.cpp runs them: a wiring pin that only reads text
        # cannot see a wrong set.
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
        body = prekill_body()
        self.assertIn("PrekillUnitRows(*plan, units, prekillBefore)", body)
        match = text("forever/src/host/run/TbPlanMatch.h")
        start = match.index("inline std::vector<StepUnit> PrekillUnitRows(")
        fn = match[start:match.index("\n}\n", start)]
        self.assertIn("i < plan.steps.size() && i < beforeStep", fn)
        self.assertIn("PlanStepKind::Pull", fn)
        self.assertIn("PlanStepKind::Boss", fn)
        # A row the one-to-one check could not bind exactly is counted, never guessed at.
        self.assertIn("unit->result != UnitResult::Matched", body)

    def test_the_kill_pays_no_tapper(self):
        body = prekill_body()
        # attacker == victim: Unit::Kill's isRewardAllowed is false, so no loot, XP, reputation or honor.
        self.assertIn("Unit::Kill(creature, creature, false)", body)
        # A pack member of a collected entry follows its formation leader's kill.
        self.assertIn("GetFormation()", body)
        self.assertIn("GetLeaderSpawnId()", body)

    def test_both_manuals_carry_the_entry_marked_test_setup(self):
        commander = text("docs/play/commands/commander.md")
        self.assertIn(".tb run prekill <leader> <plan> before <N>", commander)
        run_leader = text("docs/play/dungeon-run-leader.md")
        self.assertIn("prekill <leader> <plan> before <N>", run_leader)
        self.assertIn("test setup", run_leader.lower())


if __name__ == "__main__":
    unittest.main()
