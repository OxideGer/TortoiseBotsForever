"""Wiring pins for the test-setup command `.tb run prekill <leader> <plan> before <N>`.

The command lives in the one `.tb run` handler (forever/src/host/run/TbRunCommands.cpp). This proves, by reading
the sources, that (1) the verb is registered through the GM-only `.tb run` command, (2) its words are parsed as
`<leader> <plan> before <N>` and a bad one is refused before anything is read, (3) an active run of that leader is
refused before the instance is touched, (4) it works on the leader's own map instance through the plan check the run
uses, (5) the collected rows are the pull/boss rows before the start step only (TbPlanMatch.h PrekillUnitRows), and
(6) it kills through the victim-as-killer form of Unit::Kill, which pays no tapper (no loot, XP, reputation or
honor). (7) Both manuals carry the entry, marked test setup.

Run: python3 -m unittest forever/tools/test_run_prekill_wiring.py
"""
import pathlib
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

    def test_an_active_run_of_the_leader_is_refused_before_the_instance_is_touched(self):
        body = prekill_body()
        self.assertIn("RunByName(leaderName)", body)
        self.assertIn("!Ended(*running)", body)
        self.assertIn('"already-running"', body)
        # The refusal stands before the map and the plan check are read: a running tick owns the packs.
        self.assertLess(body.index('"already-running"'), body.index("CheckPlanOnMap("))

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
