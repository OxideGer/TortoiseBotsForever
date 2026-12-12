"""Wiring pins for `.tb run replan`: stop the run, swap the plan rows (the same all-or-nothing reload as `.tb plan reload`), start again at step N.

The pure verdict (which states refuse) is proven by `forever/tools/test_run_replan_check.cpp`; this file pins the command's one path: the same
reload the plan verb runs (no second copy of it), the stop before the reload and the start AFTER it, the reply's fields, the `replan` event on the
new record, and that nothing on the path teleports the party.

Run: python3 -m unittest forever/tools/test_run_replan_wiring.py
"""
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent


def text(rel):
    return (ROOT / rel).read_text()


def replan_path():
    commands = text("forever/src/host/run/TbRunCommands.cpp")
    start = commands.index("// ---- replan: stop, swap the plan rows")
    return commands[start:commands.index('if (verb == "skip")', start)]


class RunReplanWiring(unittest.TestCase):
    def test_the_run_verb_knows_replan(self):
        commands = text("forever/src/host/run/TbRunCommands.cpp")
        self.assertIn('verb != "replan"', commands)
        self.assertIn(".tb run start <leader> <plan>", commands)
        self.assertIn("| replan <leader> [from step <N> | from leg <leg>]", commands)

    def test_the_reload_is_one_shared_function(self):
        plan_commands = text("forever/src/host/run/TbPlanCommands.cpp")
        header = text("forever/src/host/run/TbPlanCommands.h")
        self.assertIn("PlanSwap ReloadPlansNow();", header)
        self.assertIn("PlanSwap ReloadPlansNow()", plan_commands)
        reload_body = plan_commands[plan_commands.index("PlanSwap ReloadPlansNow()"):]
        self.assertIn("FillUnitReloadHost(host);", reload_body)
        self.assertIn("ai::ReloadDungeonPlans(PlansInUse(), &host)", reload_body)
        # The plan verb calls the shared function instead of reading the tables itself.
        verb_body = plan_commands[plan_commands.index("if (verb == Verb::Reload)"):plan_commands.index("ai::DungeonPlan const* plan = FindPlan(")]
        self.assertIn("ReloadPlansNow()", verb_body)
        self.assertNotIn("ai::ReloadDungeonPlans(", verb_body)

    def test_the_replan_stops_before_the_reload_and_starts_after_it(self):
        body = replan_path()
        self.assertIn("StopRun(*rec, nowMs, \"replan\")", body)
        self.assertIn("ReloadPlansNow()", body)
        self.assertIn("PreflightStart(handler, leader, rec->leaderName, rec->planName, from, fromValue, untilArgs)", body)
        self.assertIn("StartRun(leader, check.plan, nowMs, check.fromStep, check.untilStep, check.untilText)", body)
        self.assertLess(body.index("StopRun("), body.index("ReloadPlansNow()"))
        self.assertLess(body.index("ReloadPlansNow()"), body.index("PreflightStart("))
        self.assertLess(body.index("PreflightStart("), body.index("StartRun("))

    def test_the_stop_is_skipped_for_an_ended_run(self):
        body = replan_path()
        self.assertIn("if (!Ended(*rec))", body)
        stopped = body.index("if (!Ended(*rec))")
        self.assertLess(stopped, body.index("StopRun("))
        self.assertLess(body.index("StopRun("), body.index("ReloadPlansNow()"))

    def test_the_refusals_come_before_the_stop(self):
        body = replan_path()
        preflight = body.index("PreflightReplan(rec)")
        self.assertLess(preflight, body.index("StopRun("))
        self.assertIn("ReplanPreflight const may = PreflightReplan(rec);", body)
        self.assertIn('if (!may.code.empty())', body)

    def test_the_replies_name_what_happened(self):
        body = replan_path()
        # swapped=no: nothing restarted
        self.assertIn('end.S("verb", "replan").B("swapped", false).B("restarted", false).T("why", swap.why)', body)
        # swapped=yes restarted=no: the start's own code
        self.assertIn('B("swapped", true).N("changes", int64(swap.changes)).B("restarted", false).S("code", startCode).T("why", why)', body)
        # swapped=yes restarted=yes
        self.assertIn('end.S("verb", "replan").B("swapped", true).N("changes", int64(swap.changes)).B("restarted", true)', body)

    def test_the_new_record_gets_the_replan_event(self):
        body = replan_path()
        self.assertIn('NoteReplan(*started.rec, nowMs, int32(check.fromStep), "plan rows reloaded: " + std::to_string(swap.changes) +', body)
        self.assertLess(body.index("StartRun("), body.index("NoteReplan(*started.rec"))
        run_cpp = text("forever/src/host/run/TbRun.cpp")
        self.assertIn('NoteWithUnit(rec, nowMs, "replan", step, -1, why);', run_cpp)
        header = text("forever/src/host/run/TbRun.h")
        self.assertIn("void NoteReplan(RunRec& rec, uint32 nowMs, int32 step, std::string const& why);", header)
        self.assertIn("bag-clear | replan | event-hp", header)

    def test_the_default_start_step_is_the_runs_own_clamped_to_the_new_plan(self):
        body = replan_path()
        self.assertIn("size_t const requested = rec->run.step;", body)
        self.assertIn("requested < plan->steps.size() ? requested : plan->steps.size() - 1", body)
        # No `from` is the start's `from step N` words, resolved by the start's own preflight.
        self.assertIn("DungeonRun::StartFrom const from = placed ? parsed.from : DungeonRun::StartFrom::Step;", body)
        self.assertIn("std::string const fromValue = placed ? parsed.value : std::to_string(current);", body)

    def test_the_words_are_the_starts_own_helpers(self):
        commands = text("forever/src/host/run/TbRunCommands.cpp")
        self.assertIn('untilArgs = DungeonRun::TakeUntil(joined);', commands)
        self.assertIn("DungeonRun::ParseStartArgs(Lower(rec->planName) + (replanRest.empty() ? \"\" : \" \" + replanRest))", commands)

    def test_the_path_neither_teleports_nor_moves_the_party(self):
        body = replan_path()
        for forbidden in ("Teleport", "TeleportBot", "Summon", "h4::"):
            self.assertNotIn(forbidden, body)

    def test_the_until_of_the_old_run_is_not_carried_over(self):
        # `untilArgs` is filled only from the words typed on the replan line, and the start's preflight resolves it against the new plan.
        body = replan_path()
        self.assertIn("untilArgs)", body)
        self.assertNotIn("rec->run.until", body)

    def test_the_command_is_documented(self):
        self.assertIn(".tb run replan <leader>", text("forever/docs/TB-COMMANDS.md"))
        self.assertIn(".tb run replan", text("docs/play/dungeon-run-leader.md"))
        self.assertIn(".tb run replan", text("docs/play/commands/commander.md"))


if __name__ == "__main__":
    unittest.main()
