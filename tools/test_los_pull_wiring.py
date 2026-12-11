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
POLICY = (ROOT / "runtime/DungeonRunPolicy.h").read_text()
RUN_ORDERS = (ROOT / "forever/src/host/run/TbRunOrders.cpp").read_text()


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
        path = body(STANDS, "static void ReadLosPath(")
        self.assertIn("(type & PATHFIND_NORMAL)", path)                  # a complete navmesh path that ends on the point
        self.assertIn("PATHFIND_INCOMPLETE", path)
        self.assertIn("<= kArriveYd", path)
        self.assertNotIn("DetourPointReachable(", path)                  # no partial path that stops short of the cover
        self.assertIn("PathInLiquid(map, way)", path)                    # ... that stays dry
        idle = body(STANDS, "static void ReadLosIdleHostiles(")
        self.assertIn("unit->IsInCombat()", idle)                        # another pack: out of combat (the pulled one is in it)
        self.assertIn("kLosPullIdleReadYd", idle)                        # one read wide enough for every follower way
        self.assertIn("LosIdleCounts(", idle)                             # ... filtered per unit
        # no sight read for a wet point, a path only for a point that no shooter sees
        self.assertLess(fn.index("c.wet = true;"), fn.index("IsInLineOfSightCompat("))
        self.assertLess(fn.index("IsInLineOfSightCompat("), fn.index("ReadLosPath(lead, map, c, &cost.pathQueries);"))

    def test_the_move_hold_is_kept_in_the_fight_and_dropped_after_it(self):
        lift = body(ORDERS, "void LiftRunHoldInFight(Player* bot, PlayerbotAI* ai)")
        # the sight pull's hold is skipped before any lift decision, and only the lead bot's
        self.assertIn("DungeonRun::LosPullKeepsHold(runRec->run)", lift)
        self.assertIn("runRec->leader == bot->GetGUID()", lift)
        # ... but only once the lift is due (a fight with a mob on a party member): not on every tick of a held bot
        self.assertGreater(lift.index("LosPullKeepsHold"), lift.index("run::RunHoldLifted("))
        self.assertEqual(lift.count("RunOf(bot)"), 1)
        resume = body(ORDERS, "void ResumeLiftedRunHold(Player* bot, PlayerbotAI* ai)")
        deferred = resume.index("if (found->second.losSerial != 0)")
        self.assertIn("DungeonRun::SightHoldExit::CombatEnd", resume[deferred:])   # the deferred pull end gives the movement back
        self.assertLess(deferred, resume.index("h3::QueueOrder("))      # a sight hold is never put back
        self.assertLess(deferred, resume.index("RunHoldFate("))

    def test_the_move_is_checked_again_as_it_goes_out(self):
        i = RUN.index("!LosPointStillClear(rec, run, facts.team)")
        self.assertIn("if (!order.empty() && !losVetoed)", RUN[i:i + 700])
        self.assertLess(i, RUN.index("OrderAnswer const answer = Issue(rec, order, nowMs, DungeonRun::IsGatherOrder(run, order),"))
        self.assertIn("order == run.losOrder", RUN[i - 200:i])
        fn = body(STANDS, "bool LosPointStillClear(")
        # the search's own rules: the point read again, judged by the policy's reject kinds (path length, beside the way, uncleared pack, idle pack)
        self.assertIn("ReadLosPath(lead, map, c, nullptr)", fn)
        self.assertIn("ReadLosFollowers(lead, followers)", fn)
        self.assertIn("ReadLosIdleHostiles(lead, run, followers, idle)", fn)
        self.assertIn("LosRouteClear(run, c, ways, idle, team)", fn)             # the lead bot's way and every follower's
        self.assertIn("ReadLosFollowerWays(followers, map, c, ways, nullptr)", fn)
        search = body(STANDS, "void SearchLosPoint(")
        self.assertLess(search.index("ReadLosFollowers(lead, followers);"), search.index("ReadLosIdleHostiles(lead, run, followers, idle);"))
        self.assertIn("ReadLosPath(lead, map, c, &cost.pathQueries)", search)
        # a point the lead bot's way passes is read for the followers' own ways too, and their verdict rejects it
        self.assertIn("ReadLosFollowerWays(followers, map, c, ways, &cost.pathQueries)", search)
        self.assertIn("c.followerBad = !LosRouteClear(run, c, ways, idle, team);", search)
        followers = body(STANDS, "static void ReadLosFollowers(")
        self.assertIn("GetMemberSlots()", followers)
        self.assertIn("kLosPullMaxPathYd", followers)                     # a straggler far off is no part of it
        path = body(STANDS, "static void ReadLosPath(")
        self.assertIn("(type & PATHFIND_NORMAL)", path)                   # a complete path that ends on the point
        self.assertIn("PathInLiquid(", path)
        idle = body(STANDS, "static void ReadLosIdleHostiles(")
        self.assertIn("unit->IsInCombat()", idle)
        self.assertIn("LosIdleCounts(", idle)                             # the followers' ways there too

    def test_the_hold_starts_only_when_the_whole_party_is_out_of_sight(self):
        run = RUN
        self.assertIn("LosSightExposed(rec, run, facts.engagedUnits)", run)
        self.assertIn("DungeonRun::LosSightAnswered(run, exposed)", run)
        fn = body(STANDS, "std::vector<std::string> LosSightExposed(")
        self.assertIn("IsInLineOfSightCompat(", fn)
        self.assertIn("GetMemberSlots()", fn)                              # every bot of the party, not the lead bot alone
        self.assertIn("check(lead);", fn)
        self.assertIn("bot->GetPet()", fn)                                 # a pet follows its bot into the cover too
        self.assertIn("exposed.push_back(bot->GetName() + \"'s pet\");", fn)

    def test_a_sight_pull_hold_no_fight_lifted_is_released_when_the_pull_ends(self):
        resume = body(ORDERS, "void ResumeLiftedRunHold(Player* bot, PlayerbotAI* ai)")
        i = resume.index("if (!found->second.lifted)")
        part = resume[i:resume.index("if (found->second.losSerial != 0)")]
        self.assertIn("DungeonRun::LosPullHoldIs(losRun->run, found->second.step, found->second.losSerial)", part)   # that run's move number, on that step
        self.assertIn("losRun->runId == found->second.runId", part)
        self.assertIn("!DungeonRun::LosPullKeepsHold(losRun->run)", part)                     # only once the pull is over
        self.assertIn("ReleaseSightHold(bot, ai, DungeonRun::SightHoldExit::CombatEnd);", part)   # the owner releases it and gives the mode back
        self.assertLess(resume.index("bot->IsInCombat()"), i)                                 # out of combat only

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
        self.assertIn("e.reachesTarget = fx::UnitReachesTarget(inMeleeReach, castsAtParty,", facts)
        self.assertIn("CURRENT_AUTOREPEAT_SPELL", facts)
        self.assertIn("u.reachesTarget = e.reachesTarget;", FACTS_PURE)

    def test_the_search_reads_packs_beside_the_followers_ways_too(self):
        fn = body(STANDS, "static void ReadLosIdleHostiles(")
        self.assertIn("std::vector<Player*> const& followers", fn)
        self.assertIn("kLosPullIdleReadYd", fn)
        self.assertIn("LosIdleCounts(", fn)
        # no extra grid visit per follower: one read, filtered per unit
        self.assertEqual(fn.count("HostileCreaturesAround("), 1)
        for caller in (body(STANDS, "void SearchLosPoint("), body(STANDS, "bool LosPointStillClear(")):
            self.assertLess(caller.index("ReadLosFollowers(lead, followers);"),
                            caller.index("ReadLosIdleHostiles(lead, run, followers, idle);"))
        idle = body(POLICY, "inline bool LosIdleCounts(")
        self.assertIn("kLosPullMaxYd + kLosPullReachSlackYd + kLosPullIdleYd", idle)   # the point's own reach, outer ring included
        self.assertIn("kLosPullMaxPathYd + kLosPullPathIdleYd", idle)     # the lead and every follower
        self.assertIn("for (const PathPoint& f : followers)", idle)

    def test_the_hold_ends_when_a_shooter_sees_a_bot_again(self):
        self.assertIn("r.losSightKnown && !r.losExposed.empty()", POLICY)
        self.assertIn("a shooter sees \" + r.losExposed + \" again, fighting", POLICY)
        self.assertIn("if (r.losPhase != LosPullPhase::Go && r.losPhase != LosPullPhase::Hold)", POLICY)  # the answer is recorded in the hold too

    def test_the_hold_carries_the_sight_pulls_own_move_number(self):
        self.assertIn("++r.losMoveSerial;", POLICY)
        self.assertIn("serial == r.losMoveSerial", POLICY)
        self.assertNotIn("LosPullMoveIs", ORDERS)
        self.assertIn("hold.losSerial = o.losSerial;", body(ORDERS, "void RememberRunHold(Player* bot, Order const& o, std::string const& replacedMovement = std::string())"))
        self.assertIn("run.losMoveSerial", RUN)                           # the glue passes it to the order
        orders_h = (ROOT / "forever/src/host/run/TbRunOrders.h").read_text()
        self.assertIn("uint32 losSerial = 0", orders_h)
        api = (ROOT / "forever/src/host/TbOrdersApi.h").read_text()
        self.assertIn("uint32 losSerial = 0", api)
    def test_the_pull_end_releases_the_tank_hold_in_a_fight(self):
        i = RUN.index("run.losMoveSet && !DungeonRun::LosPullKeepsHold(run)")
        self.assertIn("h3::ReleaseLosPullHold(rec.runId)", RUN[i:i + 120])   # every ending, not only the ones with an event
        rel = body(ORDERS, "void ReleaseLosPullHold(uint32 runId)")
        self.assertIn("DungeonRun::LosPullHoldIs(runRec->run, found->second.step, found->second.losSerial)", rel)
        self.assertIn("DungeonRun::LosPullKeepsHold(runRec->run),", rel)   # only once the pull is over
        self.assertIn("ReleaseSightHold(bot, AiOf(bot), DungeonRun::SightHoldExit::PullEnd);", rel)
        hold = body(ORDERS, "void ReleaseSightHold(Player* bot, PlayerbotAI* ai, DungeonRun::SightHoldExit exit)")
        self.assertIn("DungeonRun::SightHoldExitRestoresMovement(exit, inCombat)", hold)   # the exit table decides, not the caller
        # A pull end in a fight drops the stay now and leaves the movement to the out-of-combat resume (its record stays, marked lifted).
        defer = hold.index("if (!owned || !DungeonRun::SightHoldExitRestoresMovement(exit, inCombat))")
        self.assertIn("if (owned && exit == DungeonRun::SightHoldExit::PullEnd)", hold[defer:])
        self.assertLess(hold.index("found->second.lifted = true;"), hold.index("ai->LiftRunHold(false);"))
        # ... and a record a newer order took is forgotten without a lift.
        self.assertIn("else\n            RunHolds().erase(found);", hold)
        # Out of a fight, and for a refused move, a leave or a death in one, the owner lifts the stay and gives the replaced movement back.
        self.assertIn("ai->LiftRunHold(true, DungeonRun::LosHoldRestoredMovement(hold.replacedMovement, ai->GetDefaultMovementStrategy()));", hold)
        self.assertIn("void ReleaseLosPullHold(uint32 runId);", (ROOT / "forever/src/host/TbOrdersApi.h").read_text())

    def test_a_sight_move_that_outlived_its_pull_is_dropped(self):
        live = body(ORDERS, "bool LosPullMoveLive(Player* bot, Order const& o)")
        self.assertIn("DungeonRun::LosPullPhase::Go", live)                # the move's own phase ...
        self.assertIn("DungeonRun::LosPullPhase::Hold", live)              # ... or the hold it leads to (the queued move may still place its stay)
        self.assertIn("DungeonRun::LosPullHoldIs(rec->run, rec->run.step, o.losSerial)", live)
        run = body(ORDERS, "std::string RunVerb(Player* bot, PlayerbotAI* ai, Order const& o)")
        i = run.index("if (o.losSerial != 0 && !LosPullMoveLive(bot, o))")
        self.assertIn('return "ok";', run[i:i + 500])                      # never a late refusal the run would pause over
        self.assertLess(i, run.index('if (o.verb == "follow")'))            # before any state change
        # The queue asks the same before its own side effects: a discarded move cancels no pending interrupt.
        self.assertIn("bool const staleSightMove = order.losSerial != 0 && !LosPullMoveLive(bot, order);", ORDERS)
        self.assertIn("uint32 const droppedInterrupt = staleSightMove || staleHoldWalk ? 0", ORDERS)
        # ... before its expiry and errand clears too: a discard is never a failure the run would pause over.
        self.assertIn("bool const expired = !staleSightMove && !staleHoldWalk && now - order.queuedAt > OrderMaxAgeMs;", ORDERS)
        self.assertIn('std::string result = staleSightMove ? "ok" : staleHoldWalk ? "fail:cancelled" : expired ? "fail:expired" '
                      ': Run(bot, ai, order);', ORDERS)
        # Every queued order of the sight move carries it: the tank's come and each follower's follow (a straggler's hold is applied directly, not queued).
        self.assertEqual(RUN_ORDERS.count("batch.Back().losSerial = ctx.losSerial;"), 2)
    def test_a_late_settlement_of_the_sight_move_is_no_pause(self):
        self.assertIn("losMoveOrder", POLICY)
        refused = body(POLICY, "inline void OrderRefused(Run& r, const std::string& order, const std::string& answer, const Facts* facts = nullptr)")
        i = refused.index("if (!r.losMoveOrder.empty() && order == r.losMoveOrder)")
        self.assertIn("return;", refused[i:i + 250])
        go = refused.index("r.losPhase == LosPullPhase::Go && !r.losOrder.empty()")
        self.assertLess(go, i)                                # after the live pull's own handler

    def test_a_finished_run_ends_the_pull_and_releases_the_hold(self):
        finish = body(RUN, "uint32 Finish(RunRec& rec, uint32 nowMs, bool stopped, std::string const& why, bool deferRelease = false)")
        self.assertIn("DungeonRun::EndLosPull(rec.run);", finish)
        self.assertIn("h3::ReleaseLosPullHold(rec.runId);", finish)

    def test_a_paused_run_ends_the_pull_and_lets_the_hold_go(self):
        i = RUN.index("---- paused: only the pauses that end by themselves")
        part = RUN[i:i + 1200]
        self.assertIn("DungeonRun::EndLosPull(run);", part)
        self.assertIn("h3::ReleaseLosPullHold(rec.runId);", part)

    def test_a_straggler_follower_is_not_dragged_to_the_cover(self):
        move = body(RUN_ORDERS, "OrderAnswer DoMove(Party const& ctx, ResolvedParty const& party, od::Parsed const& p, std::string const& order, uint32 nowMs, bool gather)")
        self.assertIn("DungeonRun::LosMoveFollowerOrder(ctx.losSerial,", move)
        i = move.index("DungeonRun::LosMoveFollowerOrder(ctx.losSerial,")
        self.assertIn("DungeonRun::LosMoveFollower::Stay", move[i:])
        self.assertIn("h3::ApplyLosStragglerHold(bot, ctx.losSerial, why)", move[i:])
        self.assertIn("sightHolds.push_back(bot);", move[i:])
        self.assertLess(i, move.index('batch.Add(bot, "follow", false, false);'))

    def test_a_straggler_hold_never_resets_a_fight(self):
        # The sight pull's own stay stops the follower without the chat shortcut's `PlayerbotAI::Reset`: a straggler already fighting keeps its
        # target, its attack target and its chase when the tank walks to cover. The order path and the direct application share the one helper.
        place = body(ORDERS, "bool PlaceLosStragglerHold(Player* bot, PlayerbotAI* ai, Order const& o)")
        self.assertIn("WriteStay(ai,", place)
        self.assertIn("NoteRunHold(bot, ai, o, replaced);", place)
        self.assertNotIn("Reset(", place)
        run = ORDERS[ORDERS.index("std::string RunVerb(Player* bot, PlayerbotAI* ai, Order const& o)"):]
        stay = run.index('if (o.verb == "stay")')
        shortcut = run.index('act("stay chat shortcut"', stay)
        light = run[stay:shortcut]
        self.assertIn("if (o.losSerial != 0)", light)
        self.assertIn("PlaceLosStragglerHold(bot, ai, o)", light)
        self.assertNotIn("Reset(", light)

    def test_a_straggler_hold_keeps_a_fighters_chase(self):
        # The hold goes into the engines that walk the bot toward its commander only: a stay in the combat engine stops whatever the bot is doing
        # when its state runs (StayStrategy::OnStrategyAdded -> StopMoving), so a bot already chasing its target would lose the chase. The motion
        # itself is stopped only when it is the follow walk.
        light = body(ORDERS, "bool PlaceLosStragglerHold(Player* bot, PlayerbotAI* ai, Order const& o)")
        self.assertNotIn('SetMovementStrategy("stay")', light)          # the setter writes stay into the combat engine too
        self.assertNotIn("BotState::BOT_STATE_COMBAT", light)           # ... never here
        self.assertIn('ai->ChangeStrategyWithoutStayStop("+stay,-follow,-wander,-passive", BotState::BOT_STATE_REACTION);', light)
        self.assertIn('ai->ChangeStrategyWithoutStayStop("+stay,-follow,-wander,-passive", BotState::BOT_STATE_NON_COMBAT);', light)
        self.assertNotIn('ChangeStrategy("+stay', light)                # the add's own stop would cancel a point move too
        self.assertIn("if (DungeonRun::LosStragglerHoldStopsMotion(LosHoldMotionOf(bot)))\n        ai->StopMoving();", light)   # the follow walk, not a chase
        motion = body(ORDERS, "DungeonRun::LosHoldMotion LosHoldMotionOf(Player* bot)")
        self.assertIn("case FOLLOW_MOTION_TYPE: return DungeonRun::LosHoldMotion::Follow;", motion)
        self.assertIn("case CHASE_MOTION_TYPE: return DungeonRun::LosHoldMotion::Chase;", motion)

    def test_the_tank_waits_for_the_straggler_holds(self):
        # Every straggler's hold is pre-flighted before any is applied, and all are in place before the tank's move is queued: each bot drains its
        # own queue, and a straggler surfacing for breath defers every order, so a queued hold could still be waiting while the tank walked.
        move = body(RUN_ORDERS, "OrderAnswer DoMove(Party const& ctx, ResolvedParty const& party, od::Parsed const& p, std::string const& order, uint32 nowMs, bool gather)")
        stay = move.index("DungeonRun::LosMoveFollower::Stay")
        tail = move[stay:]
        ready = tail.index("h3::LosStragglerHoldReady(bot, ctx.losSerial, why)")
        self.assertNotIn('batch.Add(bot, "stay"', move)                      # nothing about the hold goes through a bot's queue
        preflight = tail.index("if (!PreflightBatch(batch, refusal))")
        self.assertLess(ready, preflight)                                    # every hold knows it can go before any is placed
        apply = tail.index("if (!h3::ApplyLosStragglerHold(bot, ctx.losSerial, why))")
        self.assertLess(preflight, apply)
        self.assertLess(apply, tail.index("Commit(ctx, order, nowMs, batch, answer);"))
        guard = tail.index("SightHoldGuard")
        self.assertLess(preflight, guard)                                    # only the apply can still fail now
        self.assertLess(guard, apply)
        self.assertIn("h3::ReleaseLosStragglerHold(held)", tail[guard:])
        self.assertLess(tail.index("h3::ReleaseLosStragglerHold(held)"), tail.index("sightHoldGuard.keep = true;"))
        self.assertIn('Refuse("straggler-hold", NameOf(bot) + " " + why', move)
        # The pre-flight names every way a bot cannot take the hold now; the apply places it only once that said it can.
        block = body(ORDERS, "bool LosStragglerHoldRefusal(Player* bot, PlayerbotAI* ai, uint32 losSerial, std::string& why)")
        self.assertIn("DungeonRun::LosStragglerHoldBlocked(", block)
        self.assertIn("ai::SurfacingForBreath(ai)", block)
        for reason in ("is dead or out of the world", "is teleporting", "is on a taxi", "has no engine", "is surfacing for breath",
                       "is no longer part of the line-of-sight pull"):
            self.assertIn(reason, block)
        apply_fn = body(ORDERS, "bool ApplyLosStragglerHold(Player* bot, uint32 losSerial, std::string& why)")
        self.assertLess(apply_fn.index("LosStragglerHoldRefusal(bot, ai, losSerial, why)"),
                        apply_fn.index("PlaceLosStragglerHold(bot, ai, order)"))
        self.assertIn('why = "would not take the stay";', apply_fn)

    def test_an_unrelated_order_keeps_the_straggler_hold(self):
        # A repair, a sell, a tactic leave the movement alone: dropping the hold's record there would orphan its stay, and the pull's end could never
        # give the follow back. Only an order that takes the movement (its stay gone, a mode back, the claim gone) ends it, as NewerMovementOrder.
        run = body(ORDERS, "std::string Run(Player* bot, PlayerbotAI* ai, Order const& o)")
        self.assertIn("(ai->RunHoldActive() || sightHeld->second.lifted);", run)   # a deferred hold still belongs to the pull
        self.assertIn("if (!holdOrder && !sightOwned)", run)              # an ordinary hold's claim still ends before the order
        self.assertIn("std::string const result = RunVerb(bot, ai, o);", run)
        settle = run.index("if (sightOwned && !holdOrder)")
        self.assertIn("DungeonRun::SightHoldExit::NewerMovementOrder", run[settle:])
        self.assertLess(settle, run.index("return result;"))
        self.assertIn("after->second.lifted ? !ai->HasActiveMovementStrategy() : SightHoldStands(ai)", run[settle:])
        self.assertNotIn('o.verb == "repair"', run)                       # no second verb list: the bot's own engines say what changed
        stands = body(ORDERS, "bool SightHoldStands(PlayerbotAI* ai)")
        self.assertIn('ai->HasStrategy("stay", BotState::BOT_STATE_NON_COMBAT)', stands)
        self.assertIn('for (char const* mode : { "follow", "wander", "passive" })', stands)

    def test_a_refused_sight_move_places_no_hold_to_roll_back(self):
        # A refusal over a later participant (a straggler on a taxi, a follower whose order would not pre-flight) happens before any hold is placed,
        # so the refused move changes no follower's movement, in a fight too; the rollback left is the apply's own, and it restores at once.
        move = body(RUN_ORDERS, "OrderAnswer DoMove(Party const& ctx, ResolvedParty const& party, od::Parsed const& p, std::string const& order, uint32 nowMs, bool gather)")
        tail = move[move.index("DungeonRun::LosMoveFollower::Stay"):]         # past the direct-step branch's own batch
        ready = tail.index("if (!h3::LosStragglerHoldReady(bot, ctx.losSerial, why))")
        preflight = tail.index("if (!PreflightBatch(batch, refusal))")
        apply = tail.index("if (!h3::ApplyLosStragglerHold(bot, ctx.losSerial, why))")
        self.assertLess(ready, preflight)                                  # every participant and hold checked first
        self.assertLess(preflight, apply)                                  # ... then the batch, then the holds
        self.assertLess(apply, tail.index("Commit(ctx, order, nowMs, batch, answer);"))
        rollback = body(ORDERS, "void ReleaseLosStragglerHold(Player* bot)")
        self.assertIn("DungeonRun::SightHoldExit::RefusedMove", rollback)
        # The table restores the movement for that exit in a fight too: the move never went out, so nothing may change for the rest of the fight.
        table = POLICY[POLICY.index("inline bool SightHoldExitRestoresMovement("):]
        self.assertIn("case SightHoldExit::PullEnd: return !inCombat;", table[:900])
        self.assertIn("default: return true;", table[:900])

    def test_every_sight_hold_exit_releases_through_the_owner(self):
        # The one owner's lifecycle: every way out names itself, its call site passes its own exit, and the release is the one place the record, the
        # run's entry and the movement follow the policy's table. A new exit without a call site (or a site bypassing the owner) fails this table.
        exits = {
            "NewerMovementOrder": "ReleaseSightHold(bot, ai, DungeonRun::SightHoldExit::NewerMovementOrder);",
            "PullEnd": "ReleaseSightHold(bot, AiOf(bot), DungeonRun::SightHoldExit::PullEnd);",
            "RefusedMove": "ReleaseSightHold(bot, bot ? AiOf(bot) : nullptr, DungeonRun::SightHoldExit::RefusedMove);",
            "MemberLeaves": "ReleaseSightHold(bot, AiOf(bot), DungeonRun::SightHoldExit::MemberLeaves);",
            "Death": "ReleaseSightHold(bot, bot ? AiOf(bot) : nullptr, DungeonRun::SightHoldExit::Death);",
            "CombatEnd": "ReleaseSightHold(bot, ai, DungeonRun::SightHoldExit::CombatEnd);",
        }
        for name, call in exits.items():
            self.assertIn(call, ORDERS, name)                              # the exit's own call site
        self.assertIn("ReleaseLosStragglerHoldOnDeath(bot);", ORDERS)      # the tick's death exit
        self.assertNotIn("SightHoldExit::UnrelatedOrder;", ORDERS)         # keeping the hold is no release at all
        release = body(ORDERS, "void ReleaseSightHold(Player* bot, PlayerbotAI* ai, DungeonRun::SightHoldExit exit)")
        self.assertIn("EraseSightHoldEntry(hold.runId, bot->GetGUID());", release)   # the run's entry goes with the record
        self.assertIn("DungeonRun::SightHoldExitRestoresMovement(exit, inCombat)", release)   # the table decides, not the caller
        self.assertLess(release.index("RunHolds().erase(found);"), release.index("ai->LiftRunHold(true,"))
        # Every table entry exists in the policy's own enum (the host cannot invent an exit the table does not know).
        policy_exits = POLICY[POLICY.index("enum class SightHoldExit"):POLICY.index("};", POLICY.index("enum class SightHoldExit"))]
        for name in exits:
            self.assertIn(name + ",", policy_exits)

    def test_a_straggler_hold_survives_the_live_pulls_fight(self):
        # The hold the move placed stays through the fight the pull exists for: the lift is for movement orders that have to move, and this stay
        # lives in the non-combat and reaction engines (its chase is the combat engine's). Same run, that step, that move number.
        lift = body(ORDERS, "void LiftRunHoldInFight(Player* bot, PlayerbotAI* ai)")
        i = lift.index("DungeonRun::LosHoldKeptWithPull(")
        self.assertIn("sightHold->second.runId, runRec->runId", lift[i:])
        self.assertIn("DungeonRun::LosPullKeepsHold(runRec->run),", lift[i:])
        self.assertIn("DungeonRun::LosPullHoldIs(runRec->run, sightHold->second.step, sightHold->second.losSerial)", lift[i:])
        self.assertIn("runRec->run.state == DungeonRun::State::Running", lift[i - 200:i + 60])
        self.assertLess(i, lift.index("ai->LiftRunHold("))                       # decided before any lift

    def test_a_straggler_hold_that_cannot_be_placed_abandons_the_sight_move(self):
        # A refused sight move ends the pull and the fight goes on as the bots' own; nothing pauses over it.
        refused = POLICY[POLICY.index("// The line-of-sight pull's move (LosPullTick)") :]
        self.assertIn('LosPullEnd(r, "line-of-sight pull refused (', refused[:900])

    def test_an_ending_sight_pull_releases_every_hold_it_placed(self):
        # The pull end releases the straggler's hold too, not the lead's alone: an unlifted member hold is otherwise parked until a later order.
        rel = body(ORDERS, "void ReleaseLosPullHold(uint32 runId)")
        self.assertIn("for (ObjectGuid const& guid : sightHolds)", rel)
        self.assertIn("found->second.runId != runId", rel)
        self.assertIn("DungeonRun::LosHoldReleasedWithPull(found->second.runId, runRec->runId,", rel)
        self.assertIn("ReleaseSightHold(bot, AiOf(bot), DungeonRun::SightHoldExit::PullEnd);", rel)

    def test_a_straggler_hold_never_cancels_a_move_it_does_not_own(self):
        # The engines' stay copy stops any motion generator when its own state runs (StayStrategy::OnStrategyAdded), so a straggler already on a
        # point move would lose it before the explicit follow-only stop is asked. The hold writes stay without that hook and stops only the follow.
        place = body(ORDERS, "bool PlaceLosStragglerHold(Player* bot, PlayerbotAI* ai, Order const& o)")
        self.assertLess(place.index("std::string const replaced = MovementModeOf(ai);"),
                        place.index("ai->ChangeStrategyWithoutStayStop("))
        self.assertNotIn('ai->ChangeStrategy("+stay', place)
        ai_cpp = (ROOT / "ai/playerbot/PlayerbotAI.cpp").read_text()
        change = body(ai_cpp, "void PlayerbotAI::ChangeStrategyWithoutStayStop(std::string const& names, BotState type)")
        self.assertIn("bool const wasActive = stayStopOnAdd_;", change)
        self.assertLess(change.index("stayStopOnAdd_ = false;"), change.index("ChangeStrategy(names, type);"))
        self.assertLess(change.index("ChangeStrategy(names, type);"), change.index("stayStopOnAdd_ = wasActive;"))
        stay = (ROOT / "ai/playerbot/strategy/generic/StayStrategy.cpp").read_text()
        hook = body(stay, "void StayStrategy::OnStrategyAdded(BotState state)")
        self.assertLess(hook.index("ai->StayStopOnAddActive()"), hook.index("ai->StopMoving();"))   # the only stop is the caller's follow one

    def test_the_pull_end_touches_only_the_holds_its_run_placed(self):
        # A completed pull leaves losMoveSet set, so its release gate stays open for every update of the step: the release must not walk every run
        # hold and look up the owning run of every online sight-held bot again. The run that placed them names its own bots, and the entry goes with
        # the release (deferred holds included: their movement is the out-of-combat resume's).
        rel = body(ORDERS, "void ReleaseLosPullHold(uint32 runId)")
        self.assertIn("auto const tracked = RunSightHolds().find(runId);", rel)
        self.assertLess(rel.index("if (tracked == RunSightHolds().end())"), rel.index("ObjectAccessor::FindPlayer(guid)"))
        self.assertIn("RunSightHolds().erase(tracked);", rel)
        self.assertNotIn("for (auto const& hold : RunHolds())", rel)
        remember = body(ORDERS, "void RememberRunHold(Player* bot, Order const& o, std::string const& replacedMovement = std::string())")
        self.assertIn("if (hold.losSerial != 0 && hold.runId != 0)", remember)
        self.assertIn("RunSightHolds()[hold.runId].insert(bot->GetGUID());", remember)
        self.assertLess(remember.index("RunSightHolds()[hold.runId].insert"), remember.index("RunHolds()[bot->GetGUID()] = hold;"))
        self.assertEqual(RUN.count("h3::ReleaseLosPullHold(rec.runId);"), 3)   # the gate, the pause and the finish

    def test_a_departing_member_takes_the_sight_hold_with_it(self):
        # RunOf reads the roster the binding is being removed from: a member that leaves keeps its stay unless the hold is released while the roster
        # still names it, so the release runs before the entry goes. Both roster drops (the binding sync and the player-led roster) do it.
        rel = body(RUN, "void ReleaseMember(RunRec& rec, ObjectGuid guid)")
        self.assertIn("h3::ReleaseLosStragglerHoldOfRun(bot, rec.runId);", rel)
        self.assertLess(rel.index("h3::ReleaseLosStragglerHoldOfRun("), rel.index("rec.bound.erase(it);"))
        drop = body(RUN, "void SyncPlayerLedRoster(RunRec& rec, Group* group, uint32 nowMs)")
        self.assertIn("h3::ReleaseLosStragglerHoldOfRun(bot, rec.runId);", drop)
        self.assertLess(drop.index("h3::ReleaseLosStragglerHoldOfRun("), drop.index("rec.bound.erase(guid);"))
        # Only that run's sight hold, by its number (a restarted run starts its move numbers again); a newer order's hold is not this run's.
        of = body(ORDERS, "void ReleaseLosStragglerHoldOfRun(Player* bot, uint32 runId)")
        self.assertIn("DungeonRun::LosHoldReleasesWithBinding(found->second.losSerial != 0, found->second.runId, runId)", of)
        self.assertIn("ReleaseSightHold(bot, AiOf(bot), DungeonRun::SightHoldExit::MemberLeaves);", of)
        self.assertIn("void ReleaseLosStragglerHoldOfRun(Player* bot, uint32 runId);",
                      (ROOT / "forever/src/host/TbOrdersApi.h").read_text())

    def test_a_released_straggler_hold_gives_back_the_follow_it_replaced(self):
        # The hold's release restores the movement it replaced (the follow the straggler was walking on), never the bot's configured default: an
        # unhired bot's wander default would leave the party split although the tank never moved. A refused move's rollback takes the same path.
        place = body(ORDERS, "bool PlaceLosStragglerHold(Player* bot, PlayerbotAI* ai, Order const& o)")
        self.assertLess(place.index("std::string const replaced = MovementModeOf(ai);"), place.index("ai->ChangeStrategyWithoutStayStop("))
        self.assertIn("NoteRunHold(bot, ai, o, replaced);", place)
        mode = body(ORDERS, "std::string MovementModeOf(PlayerbotAI* ai)")
        self.assertIn("ai::kMovementModeStrategies", mode)
        self.assertIn("ai->HasStrategy(mode, BotState::BOT_STATE_NON_COMBAT)", mode)
        self.assertIn("ai->HasStrategy(mode, BotState::BOT_STATE_REACTION)", mode)
        hold = body(ORDERS, "void ReleaseSightHold(Player* bot, PlayerbotAI* ai, DungeonRun::SightHoldExit exit)")
        self.assertIn("DungeonRun::LosHoldRestoredMovement(hold.replacedMovement, ai->GetDefaultMovementStrategy())", hold)
        resume = body(ORDERS, "void ResumeLiftedRunHold(Player* bot, PlayerbotAI* ai)")
        self.assertNotIn("EnsureDefaultMovementStrategy", resume)          # the configured default never replaces the follow the hold took
        self.assertIn("DungeonRun::SightHoldExit::CombatEnd", resume)      # the deferred pull end goes through the same release
        lift = body(ORDERS, "void LiftRunHoldInFight(Player* bot, PlayerbotAI* ai)")
        self.assertIn("ai->LiftRunHold(restoreDefault, replacedMovement);", lift)
        ai_cpp = (ROOT / "ai/playerbot/PlayerbotAI.cpp").read_text()
        restore = body(ai_cpp, "void PlayerbotAI::RestoreRunHoldMovement(std::string const& replaced)")
        self.assertIn("if (HasActiveMovementStrategy())", restore)         # a newer movement order is never replaced
        self.assertIn("SetMovementStrategy(replaced.empty() ? GetDefaultMovementStrategy() : replaced);", restore)

    def test_the_idle_read_covers_the_outer_ring(self):
        self.assertIn("kLosPullMaxYd + kLosPullReachSlackYd)", POLICY)      # the point acceptance
        self.assertIn("kLosPullMaxYd + kLosPullReachSlackYd + kLosPullIdleYd", POLICY)   # the read's own reach
        idle = body(STANDS, "static void ReadLosIdleHostiles(")
        self.assertIn("kLosPullMaxYd + kLosPullReachSlackYd + kLosPullIdleYd", idle)

if __name__ == "__main__":
    unittest.main()
