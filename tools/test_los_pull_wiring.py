"""The line-of-sight pull's glue (#957, AiPlayerbot.DungeonRunLosPull): the key's default and its copy into the run's facts, the
glue's search that answers the policy's request once, and the search's rules (no liquid, a complete navmesh path, a sight ray per
shooter, only units out of combat count as another pack). The pure rules are in tools/test_dungeon_run_policy.cpp."""
import pathlib
import re
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]
CONFIG = (ROOT / "ai/playerbot/PlayerbotAIConfig.cpp").read_text()
CONF_DIST = (ROOT / "forever/conf/aiplayerbot.conf.dist").read_text()
FACTS = (ROOT / "forever/src/host/run/TbRunFacts.cpp").read_text()
FACTS_PURE = (ROOT / "forever/src/host/run/TbRunFactsPure.h").read_text()
RUN = (ROOT / "forever/src/host/run/TbRun.cpp").read_text()
STANDS = (ROOT / "forever/src/host/run/TbRunStands.cpp").read_text()


def body(text, start, end="\n}\n"):
    i = text.index(start)
    return text[i:text.index(end, i + len(start))]


class LosPullWiringTest(unittest.TestCase):
    def test_key_is_off_by_default_everywhere(self):
        self.assertIn('dungeonRunLosPull = config.GetBoolDefault("AiPlayerbot.DungeonRunLosPull", false);', CONFIG)
        self.assertRegex(CONF_DIST, r"(?m)^AiPlayerbot\.DungeonRunLosPull = 0$")
        self.assertIn("bool losPull = false;", FACTS_PURE)

    def test_key_reaches_the_facts_every_tick(self):
        self.assertIn("c.losPull = sPlayerbotAIConfig.dungeonRunLosPull;", FACTS)
        self.assertIn("f.losPull = c.losPull;", FACTS_PURE)

    def test_the_search_answers_the_policys_request_once(self):
        i = RUN.index("if (run.losPullWanted)")
        block = RUN[i:RUN.index("(void)DungeonRun::SpeedRateNow", i)]
        self.assertIn("SearchLosPoint(rec, run, facts.team, &cost);", block)
        # the search is the only caller of the policy's answer, so a request is answered in the tick it is made
        self.assertEqual(STANDS.count("LosPullPicked(run, candidates, idle, team);"), 2)

    def test_the_search_rules(self):
        fn = body(STANDS, "void SearchLosPoint(")
        self.assertIn("InLiquid(map, px, py, ground)", fn)               # no stand in liquid
        self.assertIn("c.wet = true;", fn)
        self.assertIn("IsInLineOfSightCompat(map, px, py, ground + 2.0f, shooter.x, shooter.y, shooter.z + 2.0f, true)", fn)
        self.assertIn("(type & PATHFIND_NORMAL)", fn)                    # a complete navmesh path that ends on the point
        self.assertIn("PATHFIND_INCOMPLETE", fn)
        self.assertIn("<= kArriveYd", fn)
        self.assertNotIn("DetourPointReachable(", fn)                    # no partial path that stops short of the cover
        self.assertIn("PathInLiquid(map, way)", fn)                      # ... that stays dry
        self.assertIn("!unit->IsInCombat()", fn)                         # another pack: out of combat
        self.assertIn("kLosPullMaxYd", fn)                               # within the stand's reach
        # no sight read for a wet point, a path only for a point that no shooter sees
        self.assertLess(fn.index("c.wet = true;"), fn.index("IsInLineOfSightCompat("))
        self.assertLess(fn.index("IsInLineOfSightCompat("), fn.index("PathGenerator path(lead);"))


if __name__ == "__main__":
    unittest.main()
