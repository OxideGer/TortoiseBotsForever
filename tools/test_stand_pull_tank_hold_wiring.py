"""The stand pull's tank hold and line-of-sight pause (#1016, AiPlayerbot.DungeonRunStandPullLeash / DungeonRunStandPullLosPause): the
keys' defaults and their copy into the run's facts, the glue's sight answer (UnitFact::losKnown), the tank hold's place in the run's
tick and the host's lift (#846 LiftRunHoldInFight) that must not undo it. The pure rules are in tools/test_dungeon_run_policy.cpp."""
import pathlib
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]
CONFIG = (ROOT / "ai/playerbot/PlayerbotAIConfig.cpp").read_text()
CONF_DIST = (ROOT / "forever/conf/aiplayerbot.conf.dist").read_text()
FACTS = (ROOT / "forever/src/host/run/TbRunFacts.cpp").read_text()
FACTS_PURE = (ROOT / "forever/src/host/run/TbRunFactsPure.h").read_text()
ORDERS = (ROOT / "forever/src/host/TbOrders.cpp").read_text()
POLICY = (ROOT / "runtime/DungeonRunPolicy.h").read_text()


def body(text, start, end="\n}\n"):
    i = text.index(start)
    return text[i:text.index(end, i + len(start))]


class StandPullTankHoldWiringTest(unittest.TestCase):
    def test_keys_are_on_by_default_everywhere(self):
        for key in ("StandPullLosPause", "StandPullLeash"):
            self.assertIn(f'dungeonRun{key} = config.GetBoolDefault("AiPlayerbot.DungeonRun{key}", true);', CONFIG)
            self.assertRegex(CONF_DIST, rf"(?m)^AiPlayerbot\.DungeonRun{key} = 1$")

    def test_keys_reach_the_facts_every_tick(self):
        for member, key in (("standPullLosPause", "StandPullLosPause"), ("standPullLeash", "StandPullLeash")):
            self.assertIn(f"c.{member} = sPlayerbotAIConfig.dungeonRun{key};", FACTS)
            self.assertIn(f"f.{member} = c.{member};", FACTS_PURE)
            self.assertIn(f"bool {member} = true;", FACTS_PURE)  # the config struct's default is the key's

    def test_the_sight_answer_marks_the_unit_as_asked(self):
        fn = body(FACTS_PURE, "inline std::size_t FillStandPullUnits(")
        self.assertIn("u.losKnown = wantLos;", fn)
        self.assertLess(fn.index("if (!o.read)"), fn.index("u.losKnown = wantLos;"))  # an unresolved handle is no answer

    def test_the_hold_ticks_after_the_leash_and_the_pull_arms_it(self):
        tick = POLICY[POLICY.index("inline std::string TickBody("):]
        self.assertLess(tick.index("StandLeashTick(r, f, dt);"), tick.index("StandTankHoldTick(r, f, dt, order)"))
        self.assertIn("if (StandTankHoldTick(r, f, dt, order))", tick)
        pull = body(POLICY, "inline void PullUnit(", "\n}\n\n// The step's pull is out")
        self.assertLess(pull.index("ArmStandLeash(r, f,"), pull.index("ArmStandTankHold(r, f,"))
        self.assertIn("StandPullNoLosCheck(r, f, u, hop, body)", pull)
        self.assertLess(pull.index("StandPullNoLosCheck("), pull.index("HoldForShot(r, f, u, dt, order, hop)"))
        self.assertLess(pull.index("StandPullNoLosCheck("), pull.index('order = body ? "pull "'))

    def test_the_host_lift_keeps_the_stand_hold(self):
        lift = body(ORDERS, "void LiftRunHoldInFight(Player* bot, PlayerbotAI* ai)")
        # kept before any lift decision, and only for the lead bot of a running run
        self.assertIn("DungeonRun::StandTankHoldKeeps(standRec->run)", lift)
        self.assertIn("standRec->leader == bot->GetGUID()", lift)
        self.assertLess(lift.index("StandTankHoldKeeps"), lift.index("run::RunHoldLifted("))

    def test_the_hold_is_kept_only_while_running_and_not_released(self):
        fn = body(POLICY, "inline bool StandTankHoldKeeps(const Run& r)")
        for part in ("State::Running", "r.standHoldKeeps", "!r.standHoldReleased", "r.standHoldStep == r.step"):
            self.assertIn(part, fn)


if __name__ == "__main__":
    unittest.main()
