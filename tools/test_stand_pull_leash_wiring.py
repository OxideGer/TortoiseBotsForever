"""The stand-pull leash's glue (#945 r5/r6): the per-tick walk back (TbOrders.cpp SuperviseStandLeash) and the sight reads in
ReachTargetActions.cpp. The pure rules are in tools/test_dungeon_run_policy.cpp; these pins keep the guards the policy cannot see:
nobody is walked mid-cast, a healer is not walked out of reach or sight of the tank, and a walk (or a hold of a defence unit) needs
a point that sees the member's target."""
import pathlib
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]
ORDERS = (ROOT / "forever/src/host/TbOrders.cpp").read_text()
REACH = (ROOT / "ai/playerbot/strategy/actions/ReachTargetActions.cpp").read_text()
REACH_H = (ROOT / "ai/playerbot/strategy/actions/ReachTargetActions.h").read_text()
STRATEGY = (ROOT / "ai/playerbot/strategy/generic/CombatStrategy.cpp").read_text()
WAIT_ACTION = (ROOT / "ai/playerbot/strategy/actions/WaitForAttackAction.cpp").read_text()
POLICY = (ROOT / "ai/playerbot/policy/combat/StandPullLeashPolicy.h").read_text()
RUN = (ROOT / "forever/src/host/run/TbRun.cpp").read_text()
PLAN_H = (ROOT / "forever/src/host/run/TbRunPlan.h").read_text()
RUN_POLICY = (ROOT / "runtime/DungeonRunPolicy.h").read_text()
FACTS = (ROOT / "forever/src/host/run/TbRunFacts.cpp").read_text()


def body(text, start, end="\n}\n"):
    i = text.index(start)
    return text[i:text.index(end, i + len(start))]


class StandPullLeashWiringTest(unittest.TestCase):
    def test_supervise_guards_cast_before_the_walk(self):
        fn = body(ORDERS, "bool SuperviseStandLeash(Player* bot, PlayerbotAI* ai)")
        cast = fn.index("bot->IsNonMeleeSpellCast(false, false, true)")
        call = fn.index("ai::StandPullLeashSupervise(ai, bot, wx, wy, wz)")
        move = fn.index("MovePointCompat(")
        self.assertLess(cast, call)  # every member, not only healers, and before the throttle stamps
        self.assertLess(call, move)

    def test_healer_guard_reads_range_and_sight_of_the_tank(self):
        fn = body(ORDERS, "bool SuperviseStandLeash(Player* bot, PlayerbotAI* ai)")
        heal = fn.index("PlayerbotAI::IsHeal(bot, true)")
        self.assertIn('ai->GetRange("spell")', fn[heal:])
        self.assertIn("IsInLineOfSightCompat(", fn[heal:])
        self.assertLess(heal, fn.index("MovePointCompat("))

    def test_engine_tick_runs_the_supervision(self):
        fn = body(ORDERS, "void BeforeEngineTick(Player* bot, PlayerbotAI* ai)", "\n}\n")
        self.assertIn("SuperviseStandLeash(bot, ai);", fn)

    def test_walk_back_needs_a_point_that_sees_the_target(self):
        fn = body(REACH, "bool ai::StandPullLeashSupervise(")
        self.assertIn("StandPullPointSees(bot, target, wx, wy, wz)", fn)
        self.assertIn("facts.pointSees = false;", fn)
        self.assertIn("if (s.hasTarget && !s.pointSees)", POLICY)

    def test_walk_back_takes_its_throttle_slot_before_the_sight_ray(self):
        # #949 r6 L1: a member whose walk-back point is blind must not cast a ray every engine tick.
        fn = body(REACH, "bool ai::StandPullLeashSupervise(")
        self.assertLess(fn.index("lastWalk[key] = now;"), fn.index("StandPullPointSees(bot, target, wx, wy, wz)"))

    def test_walk_back_stays_where_the_point_is_out_of_range_of_a_defence_unit(self):
        # #949 r6 L2: the policy's last word is the range of the walk-back point from a unit that attacks the party.
        fn = body(POLICY, "inline bool StandPullLeashWalkBack(", "\n    }\n")
        self.assertIn("StandPullLeashDistance(wx, wy, wz, r.tx, r.ty, r.tz) > r.reachYd", fn)

    def test_tank_reach_is_held_by_the_leash(self):
        # #949 dme-9: the tank is no longer exempt from the leash's reach hook: its own rule (StandPullTankReach) decides.
        fn = body(REACH, "int ai::StandPullLeashVerdict(")
        # The direction: held (true) is the hook's 1, free is 0. Flipping either end would hold nothing / everything.
        # fu-holdleash: the stand hold answers first, then a sweeping hold's own leash (HoldTankHeld) in the same direction.
        self.assertIn("if (StandPullTankHeld(bot, target, leash, facts))", fn)
        self.assertIn("return HoldTankHeld(bot, target) ? 1 : 0;", fn)
        self.assertLess(fn.index("StandPullTankHeld("), fn.index("return HoldTankHeld(bot, target) ? 1 : 0;"))
        self.assertLess(fn.index("StandLeashOfMember("), fn.index("StandPullTankHeld("))
        helper = body(REACH, "bool StandPullTankHeld(", "\n}\n")
        self.assertRegex(helper, r"if \(ai::StandPullTankReach\(leash, facts\) == ai::StandPullReach::Free\)\s*return false;")
        self.assertTrue(helper.rstrip().endswith("return true;"))  # past the Free check the tank is held
        self.assertIn("victimOwner != bot", helper)  # a unit on the tank itself is not 'hitting another member'

    def test_the_whole_leash_reaches_the_member_reads(self):
        # #949 review H1: the run's give-up (tankReleased) and the members' suspension are fields of the leash the run builds
        # (StandLeashFor); the bridge hands the leash whole to every reader, never field by field (a copy of x/y/z/fightMs alone
        # left the release in the run: it logged `hold released` while the tank kept holding).
        self.assertIn("l.tankReleased = r.standLeashReleased;", body(RUN_POLICY, "inline ai::StandPullLeash StandLeashFor("))
        self.assertIn("l.membersSuspended =", body(RUN_POLICY, "inline ai::StandPullLeash StandLeashFor("))
        bridge = body(RUN, "bool StandLeashOfMember(")
        self.assertIn("out = leash;", bridge)
        self.assertNotRegex(bridge, r"fightMs\s*=")
        self.assertIn("bool StandLeashOfMember(Player* member, ai::StandPullLeash& leash,", PLAN_H)
        callers = [REACH[i:i + 200] for i in range(len(REACH)) if REACH.startswith("StandLeashOfMember(", i)]
        self.assertEqual(len(callers), 4)  # the member verdict, the tank's chase end, the supervision, the pull window's leash read
        for call in callers:
            self.assertRegex(call, r"StandLeashOfMember\(bot, (leash|tankLeash), ")
        # the tank's own reach reads the release from that leash, and the members' rules read the suspension from it
        self.assertIn("l.tankReleased", body(POLICY, "inline StandPullReach StandPullTankReach(", "\n    }\n"))
        self.assertIn("l.membersSuspended", body(POLICY, "inline StandPullReach StandPullLeashReach(", "\n    }\n"))
        self.assertIn("l.membersSuspended", body(POLICY, "inline bool StandPullLeashWalkBack(", "\n    }\n"))

    def test_the_tank_reads_the_fleeing_state_of_its_target(self):
        # #949 review M3: a runner is the tank's to go after.
        helper = body(REACH, "bool StandPullTankHeld(", "\n}\n")
        self.assertIn("facts.fleeing = TortoiseBots::run::UnitIsFleeing(target);", helper)
        self.assertLess(helper.index("facts.fleeing ="), helper.index("StandPullTankReach("))
        self.assertIn("return IsFleeingMob(unit);", body(FACTS, "bool UnitIsFleeing(Unit* unit)"))

    def test_party_attackers_carry_their_real_health(self):
        # #949 review L1: the give-up's hp sum reads them.
        self.assertIn("u.health = attacker->GetHealth();", FACTS)

    def test_supervision_ends_a_tank_chase_past_the_edge(self):
        # #949 dme-9 review: a chase the tank already runs (it stays in melee reach, so its reach never asks again) ends too.
        fn = body(REACH, "bool ai::StandPullLeashSupervise(")
        tank = fn.index("PlayerbotAI::IsTank(bot, true)")
        self.assertLess(tank, fn.index("StandPullLeashWalkBack("))
        self.assertIn("StandPullTankHeld(bot, chased", fn[tank:fn.index("StandPullLeashWalkBack(")])
        self.assertIn("return false;", fn[tank:fn.index("StandPullLeashWalkBack(")])  # the tank is still never walked

    def test_defence_hold_needs_a_point_that_sees_the_unit(self):
        fn = body(REACH, "int ai::StandPullLeashVerdict(")
        self.assertIn("StandPullPointSees(bot, target,", fn)
        self.assertIn("facts.pointSees = false;", fn)
        self.assertIn("!r.pointSees", POLICY)

    def test_sight_helper_uses_the_compat_line_of_sight(self):
        fn = body(REACH, "bool StandPullPointSees(", "\n}\n")
        self.assertIn("IsInLineOfSightCompat(bot->GetMap()", fn)


class ProximityMineWiringTest(unittest.TestCase):
    """#1080: Gnomeregan's Dark Iron Land Mine (AvoidAoePolicy.h kProximityMines): the avoid-aoe sensor steps members out of its
    ring, a landing never lands in another mine's ring, and the stand-pull leash never walks a member into a live mine's ring."""

    def test_leash_walk_back_stays_out_of_a_live_mine_ring(self):
        fn = body(REACH, "bool ai::StandPullLeashSupervise(")
        stamp = fn.index("lastWalk[key] = now;")
        ring = fn.index("StandPullWalkEntersMineRing(bot, wx, wy, wz)")
        self.assertLess(stamp, ring)  # one scan per member per throttle window
        self.assertLess(ring, fn.index("StandPullPointSees(bot, target, wx, wy, wz)"))
        self.assertIn("return false;", fn[ring:ring + 120])

    def test_leash_reach_walk_is_held_at_a_mine_ring(self):
        fn = body(REACH, "int ai::StandPullLeashVerdict(")
        stamp = fn.index("lastMove[key] = now;")
        ring = fn.index("StandPullWalkEntersMineRing(bot, wx, wy, wz)")
        self.assertLess(stamp, ring)
        self.assertIn("return 1;", fn[ring:ring + 120])  # held: no walk this window
        self.assertLess(ring, fn.index("return 2;"))

    def test_ring_helper_reads_live_hostile_mines_of_the_listed_entries_only(self):
        fn = body(REACH, "bool ai::StandPullWalkEntersMineRing(", "\n}\n")
        self.assertIn("sPlayerbotAIConfig.avoidCreatureAuras", fn)
        self.assertIn("for (ai::ProximityMine const& mine : ai::kProximityMines)", fn)
        self.assertIn("mine.mapId != bot->GetMapId()", fn)
        self.assertIn("GetCreatureListWithEntryInGrid(found, mine.entry, scan)", fn)
        self.assertIn("!unit->IsAlive() || !sServerFacade.IsHostileTo(unit, bot)", fn)
        self.assertIn("ai::WalkEntersAoeHazard(ai::ProximityMineCircle(", fn)
        self.assertIn("bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), x, y, z", fn)  # from where the member stands

    def test_sensor_lists_the_mine_and_steps_members_out(self):
        values = (ROOT / "ai/playerbot/strategy/values/PossibleTargetsValue.cpp").read_text()
        accept = body(values, "bool PossibleTriggersValue::AcceptUnit(Unit* unit)", "\n}\n")
        self.assertIn("FindProximityMine(unit->GetMapId(), unit->GetEntry())", accept)
        self.assertIn("sPlayerbotAIConfig.avoidCreatureAuras", accept)
        move = (ROOT / "ai/playerbot/strategy/actions/MovementActions.cpp").read_text()
        sensor = body(move, "bool AvoidAoeAction::AvoidTriggerNpc(", "\n}\n")
        mine = sensor.index("FindProximityMine(unit->GetMapId(), unit->GetEntry())")
        self.assertLess(mine, sensor.index("bool const selectable"))
        self.assertIn("ProximityMineAvoidedBy(sPlayerbotAIConfig.avoidCreatureAuras, true, sServerFacade.IsHostileTo(unit, bot),", sensor)
        self.assertIn("PlayerbotAI::IsTank(bot), bot->IsInCombat())", sensor)
        self.assertIn("InsideAoeHazard(circle,", sensor)

    def test_a_live_mine_is_a_movement_hazard_for_the_roles_that_avoid_it(self):
        # Codex review of #1083: a melee bot that stepped out must not be chased back into the ring.
        trig = (ROOT / "ai/playerbot/strategy/triggers/GenericTriggers.cpp").read_text()
        fn = body(trig, "bool AoeThreatNearbyTrigger::IsActive()", "\n}\n")
        mine = fn.index("FindProximityMine(listed->GetMapId(), listed->GetEntry())")
        self.assertLess(mine, fn.index("CreatureAuraKeepout const* row = PossibleTriggersValue::KeepoutFor(ai->GetUnit(guid));"))
        block = fn[mine:fn.index("CreatureAuraKeepout const* row = PossibleTriggersValue::KeepoutFor(ai->GetUnit(guid));")]
        self.assertIn("ProximityMineAvoidedBy(true, sServerFacade.IsAlive(listed), sServerFacade.IsHostileTo(listed, bot),", block)
        self.assertIn("Hazard hazard(guid, kCreatureAuraHazardSeconds, ProximityMineHazardYd(*mine));", block)
        self.assertIn("continue;", block)

    def test_landings_clear_every_mine_ring_and_ignore_mines_as_unpulled_hostiles(self):
        move = (ROOT / "ai/playerbot/strategy/actions/MovementActions.cpp").read_text()
        fn = body(move, "bool AvoidAoeAction::StrafeToSafety(", "\n}\n")
        self.assertIn("damagingHazards.push_back(ProximityMineCircle(", fn)
        # its own scan, wide enough for the widest landing: the cached 15 yd trigger list does not reach it (Codex review of #1083)
        self.assertIn("GetCreatureListWithEntryInGrid(found, mine.entry, ProximityMineScanYd(mine))", fn)
        self.assertLess(fn.index("damagingHazards.push_back(ProximityMineCircle("), fn.index("LandingInsideHazard(damagingHazards"))
        unpulled = fn[fn.index("bool nearUnpulled = false;"):fn.index("if (nearUnpulled)")]
        self.assertIn("FindProximityMine(unit->GetMapId(), unit->GetEntry())", unpulled)


class PullWindowWiringTest(unittest.TestCase):
    """dmn-r9c (DMN step 11, round 1): under an active stand-pull leash the pull window's safe-distance walk is off for every
    member but the run's lead bot, and a healer's heals and support pass the wait while its damage waits (the exemption sits in
    the action multiplier, so ShouldWait stays true)."""

    def test_safe_distance_trigger_asks_the_leash_last(self):
        trig = (ROOT / "ai/playerbot/strategy/triggers/RangeTriggers.h").read_text()
        fn = body(trig, "class WaitForAttackSafeDistanceTrigger", "\n    };\n")
        asked = fn.index("StandPullSafeDistanceWalkOffFor(ai, bot)")
        self.assertGreater(asked, fn.index("distanceToTarget"))
        self.assertIn("return !StandPullSafeDistanceWalkOffFor(ai, bot);", fn)

    def test_should_wait_keeps_the_wait_for_every_action(self):
        fn = body(STRATEGY, "bool WaitForAttackStrategy::ShouldWait(PlayerbotAI* ai)")
        self.assertNotIn("StandPull", fn)  # the healer exemption is the multiplier's; a healer's damage still waits

    def test_multiplier_passes_only_heals_support_and_their_walk(self):
        fn = body(STRATEGY, "float WaitForAttackMultiplier::GetValue(Action* action)")
        asked = fn.index("StandPullHealerPassesWaitFor(ai, ai->GetBot())")
        self.assertIn("IsStandPullHealerSupport(action, ai->GetBot())", fn[:asked])
        self.assertLess(asked, fn.index("WaitForAttackStrategy::ShouldWait(ai) ? 0.0f : 1.0f"))
        self.assertIn("return 1.0f;", fn[asked:asked + 120])
        kind = body(STRATEGY, "bool IsStandPullHealerSupport(Action* action, Player* bot)", "\n}\n")
        for allowed in ("CastHealingSpellAction", "CurePartyMemberAction", "BuffOnPartyAction",
                        "GreaterBuffOnPartyAction", "CastProtectSpellAction", "ReachPartyMemberToHealAction"):
            self.assertIn("dynamic_cast<%s*>" % allowed, kind)
        # The party buffs and protection casts queue "reach spell" (CastBuffSpellAction): that walk passes only toward a friendly
        # party member, never toward an enemy (the leashed reach would let it approach the pack).
        self.assertIn("dynamic_cast<ReachSpellAction*>(action)", kind)
        self.assertIn("action->GetTarget()", kind)
        self.assertIn("sServerFacade.IsFriendlyTo(bot, target)", kind)
        self.assertIn("StandPullLeashVerdict(ai, bot, GetTarget(), range,", REACH_H)
        # Judgement and the melee weave are plain casts/attacks: no generic cast allowance may slip them through.
        paladin = (ROOT / "ai/playerbot/strategy/paladin/PaladinActions.h").read_text()
        self.assertIn("class CastJudgementAction : public CastMeleeDebuffSpellAction", paladin)
        self.assertNotIn("CastMeleeDebuffSpellAction", kind)  # Judgement stays waited
        self.assertNotIn("AttackAction", kind)                 # the melee swing stays waited
        self.assertNotIn("dynamic_cast<CastSpellAction*>", kind)
        self.assertNotIn("CastMeleeSpellAction", kind)
        self.assertNotIn("CureSpellAction", kind)  # the self-cure, not a party dispel

    def test_a_queued_safe_distance_walk_rechecks_the_hold(self):
        fn = body(WAIT_ACTION, "bool WaitForAttackKeepSafeDistanceAction::Execute(Event& event)")
        guard = fn.index("StandPullSafeDistanceWalkOffFor(ai, bot)")
        self.assertLess(guard, fn.index("MoveTo("))
        self.assertIn("return false;", fn[guard:guard + 70])

    def test_idle_pack_guard_reads_every_unit_of_the_read(self):
        # No cap on the read: the creature standing on the route need not come first, so a fixed number of packs read per call
        # would approve the walk with the seventeenth still on it.
        route = body(REACH, "bool ai::StandPullSupportWalkRouteVetoed(")
        self.assertIn("if (!StandPullHealerPassesWaitFor(ai, bot) || route.size() < 2)", route)  # only the window's own exemption
        self.assertNotIn("packs[", route)
        self.assertNotIn("break", route)                    # no early stop on a count: the whole read is asked
        self.assertIn("for (ObjectGuid const& guid : ", route)
        self.assertIn("StandPullSupportWalkPassesIdlePack(points.data(), points.size(),", route)
        self.assertIn('"possible targets no los"', route)   # around a corner the pack has no sight line yet
        packs = body(REACH, "static float StandPullIdlePackRadius(", "\n}\n")
        self.assertIn('"possible targets no los"', REACH[REACH.index("bool ai::StandPullSupportWalkUnrouted("):])
        self.assertIn("unit->GetVictim()", packs)           # idle: nobody has pulled it
        self.assertIn("creature->GetAttackDistance(bot)", packs)
        un = body(REACH, "bool ai::StandPullSupportWalkUnrouted(")
        self.assertIn("StandPullHealerPassesWaitFor(ai, bot)", un)
        self.assertIn("StandPullIdlePackRadius(ai, bot, guid) > 0.0f", un)
        self.assertNotIn("packs[", un)
        # The reach's own chase is not its route: with an idle unit in the read it is refused.
        chase = REACH_H[REACH_H.index("virtual bool MoveIntoRange(Unit* target, float distance)"):
                        REACH_H.index("// Inside a dungeon the core's chase generator refuses")]
        self.assertLess(chase.index("StandPullSupportWalkUnrouted(ai, bot)"), chase.index("return ChaseTo(target, distance,"))

    def test_support_walk_is_checked_on_the_route_it_walks(self):
        # The walk the exemption lets through is checked on the route its dispatch finishes with - resolved, hazard-rewritten
        # and trimmed - not on a prefix of the path the reach looked at: on a switchback an earlier waypoint is as close to the
        # patient as the chosen casting segment, so a prefix can skip the bends the walk really takes.
        move = (ROOT / "ai/playerbot/strategy/actions/MovementActions.cpp").read_text()
        dispatch = body(move, "bool MovementAction::DispatchMovement(", "\n}\n")
        self.assertIn("DispatchMovement(movePath, generatePath, masterWalking, supportWalkRouteGuard)", move)
        guard = dispatch.rindex("if (supportWalkRouteGuard)")
        self.assertGreater(guard, dispatch.index("std::size_t const airAt"))          # after the rewrites
        block = dispatch[guard:dispatch.index("std::vector<G3D::Vector3> pointPath =")]
        self.assertIn("StandPullSupportWalkRouteVetoed(ai, bot, walkedRoute)", block)
        self.assertIn("MOVE_FAIL_SUPPORT_WALK_PACK", block)
        self.assertIn("if (path.empty() || path.front().sqDistance2d(botPos) > 1.0f)", block)
        self.assertIn("walkedRoute.push_back(botPos);", block)                       # the member first: the step-away rule
        self.assertIn("walkedRoute.insert(walkedRoute.end(), path.begin(), path.end());", block)
        self.assertIn("walkedRoute.size() < 2 ||", block)                            # no route, no walk
        single = dispatch[dispatch.index("if (singlePointMove)"):guard]
        self.assertIn("MOVE_FAIL_SUPPORT_WALK_PACK", single)                         # a lone point states no route
        self.assertIn("!detailedMove && !supportWalkRouteGuard", move)               # no hop around the checked route
        # The path walk hands the guard to its own dispatch; it does not pre-check a prefix of the path.
        path = REACH_H[REACH_H.index("bool MoveIntoRangeAlongPath(Unit* target, float distance)"):
                       REACH_H.index("bool MoveIntoRangeUnderHover(")]
        self.assertNotIn("StandPullSupportWalkRouteVetoed", path)
        self.assertIn("bool const supportWalkGuard = sServerFacade.IsFriendlyTo(bot, target) && StandPullHealerPassesWaitFor(ai, bot);",
                      path)  # only a friendly walk inside the window
        self.assertIn('"move_reach", supportWalkGuard);', path)
        # The walk-near's near point is the core's: each candidate carries the guard into its dispatch.
        self.assertIn("return MoveNear(target, chaseDist, nullptr, StandPullHealerPassesWaitFor(ai, bot));", REACH_H)
        self.assertNotIn("StandPullSupportWalkVetoed", REACH_H)
        self.assertIn("MoveTo(target->GetMapId(), x, y, z, false, false, false, false, nullptr, supportWalkRouteGuard)", move)
        # The ledge step-down launches a raw two-leg spline ahead of any reach route: both legs are checked before the launch.
        ledge = body(move, "bool MovementAction::StepDownOffLedge(Unit* target)")
        veto = ledge.index("StandPullSupportWalkRouteVetoed(ai, bot, route)")
        self.assertLess(veto, ledge.index("init.Launch()"))
        legs = ledge[ledge.index("std::vector<WorldPosition> route;"):veto]
        self.assertIn("choice.edge.x", legs)   # the raw spline's edge leg
        self.assertIn("choice.point.x", legs)  # and its landing leg

    def test_glue_reads_the_leash_and_the_roles(self):
        helper = body(REACH, "static bool StandPullPullWindowLeash(", "\n}\n")
        self.assertIn("TortoiseBots::run::StandLeashOfMember(bot, leash, tankFighting, tankTarget)", helper)
        walk = body(REACH, "bool ai::StandPullSafeDistanceWalkOffFor(")
        self.assertIn("ai->HasPullWindow()", walk)  # ShouldWait runs per candidate action: no run read outside a window
        self.assertIn("StandPullSafeDistanceWalkOff(leash, tankFighting, TortoiseBots::run::StandLeashLeadOfMember(bot))", walk)
        self.assertNotIn("IsTank", walk)  # the leash's tank is the run's lead bot, not the tank role
        heal = body(REACH, "bool ai::StandPullHealerPassesWaitFor(")
        self.assertIn("StandPullHealerPassesWait(leash, tankFighting, PlayerbotAI::IsHeal(bot, true),", heal)
        self.assertIn("StandPullPullWindowLeash(bot, leash, tankFighting)", heal)

    def test_the_leash_tank_is_the_run_lead_bot(self):
        self.assertIn("bool StandLeashLeadOfMember(Player* member)", PLAN_H)
        fn = body(RUN, "bool StandLeashLeadOfMember(Player* member)", "\n}\n")
        self.assertIn("return rec->leader == guid;", fn)
        self.assertIn("if (!DungeonRun::StandLeashFor(rec->run).on)", fn)  # the run StandLeashOfMember selects


if __name__ == "__main__":
    unittest.main()
