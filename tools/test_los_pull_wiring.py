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
ORDERS = (ROOT / "forever/src/host/TbOrders.cpp").read_text()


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
        self.assertIn("unit->IsInCombat()", fn)                          # another pack: out of combat (the pulled one is in it)
        self.assertIn("kLosPullMaxYd", fn)                               # within the stand's reach
        # no sight read for a wet point, a path only for a point that no shooter sees
        self.assertLess(fn.index("c.wet = true;"), fn.index("IsInLineOfSightCompat("))
        self.assertLess(fn.index("IsInLineOfSightCompat("), fn.index("PathGenerator path(lead);"))

    def test_the_move_hold_is_kept_in_the_fight_and_dropped_after_it(self):
        lift = body(ORDERS, "void LiftRunHoldInFight(Player* bot, PlayerbotAI* ai)")
        # the sight pull's hold is skipped before any lift decision, and only the lead bot's
        self.assertIn("DungeonRun::LosPullKeepsHold(runRec->run)", lift)
        self.assertIn("runRec->leader == bot->GetGUID()", lift)
        # ... but only once the lift is due (a fight with a mob on a party member): not on every tick of a held bot
        self.assertGreater(lift.index("LosPullKeepsHold"), lift.index("run::RunHoldLifted("))
        self.assertEqual(lift.count("RunOf(bot)"), 1)
        resume = body(ORDERS, "void ResumeLiftedRunHold(Player* bot, PlayerbotAI* ai)")
        drop = resume.index("DungeonRun::LosPullMoveIs(runRec->run, hold.step, hold.spec.x, hold.spec.y, hold.spec.z)")
        self.assertLess(drop, resume.index("h3::QueueOrder("))      # dropped before it can be queued again
        self.assertLess(drop, resume.index("RunHoldFate("))

    def test_the_move_is_checked_again_as_it_goes_out(self):
        i = RUN.index("!LosPointStillClear(rec, run)")
        self.assertIn("if (!order.empty() && !losVetoed)", RUN[i:i + 700])
        self.assertLess(i, RUN.index("OrderAnswer const answer = Issue(rec, order, nowMs, DungeonRun::IsGatherOrder(run, order));"))
        self.assertIn("order == run.losOrder", RUN[i - 200:i])
        fn = body(STANDS, "bool LosPointStillClear(")
        self.assertIn("!unit->IsInCombat()", fn)                        # a pack that came by, out of combat
        self.assertIn("kLosPullIdleYd", fn)
        self.assertIn("(type & PATHFIND_NORMAL)", fn)                   # the path is read again
        self.assertIn("PathInLiquid(", fn)

    def test_the_search_log_names_why_no_point_was_found(self):
        run = (ROOT / "forever/src/host/run/TbRun.cpp").read_text()
        self.assertIn("run.losRejects.c_str()", run)
        self.assertIn('found ? "" : "; rejected: "', run)

    def test_the_search_stops_at_the_first_ring_with_a_point(self):
        fn = body(STANDS, "void SearchLosPoint(")
        ring = fn.index("for (float ring = 3.0f")
        pick = fn.index("PickLosPoint(run, candidates, idle, team) >= 0", ring)
        self.assertLess(pick, fn.index("for (int i = 0; i < 16; ++i)", ring))
        self.assertIn("break;", fn[pick:pick + 120])

    def test_the_engaged_read_carries_the_pet_victim_and_the_stun_or_root(self):
        facts = (ROOT / "forever/src/host/run/TbRunFacts.cpp").read_text()
        self.assertIn("e.victimPet = e.hitsParty && !victim->IsPlayer();", facts)
        self.assertIn("e.immobile = RootedCompat(other) || other->HasUnitState(UNIT_STATE_STUNNED);", facts)
        self.assertIn("u.victimPet = e.victimPet;", FACTS_PURE)
        self.assertIn("e.victimBot = victim->GetName();", facts)
        self.assertIn("u.victimBot = e.victimBot;", FACTS_PURE)
        self.assertIn("u.immobile = e.immobile;", FACTS_PURE)
        self.assertIn("e.reachesVictim = other->IsWithinMeleeRange(victim) ||", facts)
        self.assertIn("CURRENT_AUTOREPEAT_SPELL", facts)
        self.assertIn("u.reachesVictim = e.reachesVictim;", FACTS_PURE)

    def test_the_search_reads_packs_beside_the_ways_too(self):
        fn = body(STANDS, "void SearchLosPoint(")
        self.assertIn("kLosPullMaxPathYd + kLosPullPathIdleYd", fn)
        self.assertIn("DistLead(lead, ux, uy, uz) <= wayReach", fn)


if __name__ == "__main__":
    unittest.main()
