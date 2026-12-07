#!/usr/bin/env python3
"""Wiring of the follow step onto transports (#577; runtime/policy/movement/TransportFollowPolicy.h).

The pure decision has its own standalone test (tools/test_transport_follow_policy.cpp). These checks pin the core-side
choices that test cannot see (review of 666975d9f): both ForeverCore platform implementations count and a vehicle seat
does not, and the bot boards and leaves without any relocation or teleport, as the host ride seam does. #577 also pins
the seam side around the decision: the step off is planned from the master, an off-deck passenger is re-seated, and
catch-up/summon/hire never land on a moving platform.
"""
import pathlib
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
GLUE = (ROOT / "forever/src/host/TbEngineGlue.h").read_text()
MOVE = (ROOT / "ai/playerbot/strategy/actions/MovementActions.cpp").read_text()
FOLLOW = (ROOT / "ai/playerbot/strategy/actions/FollowActions.cpp").read_text()


def function(text, signature):
    start = text.index(signature)
    end = text.index("\n}\n", start)
    return text[start:end]


class TransportFollowWiring(unittest.TestCase):
    def test_platform_is_any_transport_base_but_a_vehicle(self):
        body = function(GLUE, "inline TransportBase* PlatformOfCompat(WorldObject const* object)")
        self.assertIn("object->GetTransport()", body)
        self.assertIn("!dynamic_cast<Vehicle*>(base)", body)
        self.assertNotIn("dynamic_cast<Transport*>", body)
        self.assertIn('#include "Vehicle.h"', GLUE)

    def test_follow_step_reads_platforms(self):
        body = function(MOVE, "bool MovementAction::FollowOnTransport(Unit* target)")
        self.assertIn("TransportBase* const botPlatform = PlatformOfCompat(bot);", body)
        self.assertIn("TransportBase* const masterPlatform = PlatformOfCompat(target);", body)
        self.assertNotIn("TransportOfCompat(", body)
        self.assertIn("if (followTarget && PlatformOfCompat(followTarget) != PlatformOfCompat(bot))", FOLLOW)

    def test_no_relocation_or_teleport(self):
        body = function(MOVE, "bool MovementAction::FollowOnTransport(Unit* target)")
        for forbidden in ("PlayerRelocation(", "TeleportTo(", "NearTeleportTo(", "Relocate("):
            self.assertNotIn(forbidden, body)
        # Boards where it stands, beside the master; leaves where it stands, then walks.
        self.assertIn("masterPlatform->AddPassenger(bot, masterPlatform->GetPositionOffsetTo(bot->GetPosition()));", body)
        leave = body[body.index("TransportFollowStep::Leave:"):]
        self.assertLess(leave.index("botPlatform->RemovePassenger(bot);"), leave.index("init.MovebyPath(walk);"))

    def test_safe_step_off_inputs(self):
        body = function(MOVE, "bool MovementAction::FollowOnTransport(Unit* target)")
        self.assertIn("in.masterFalling = target->HasUnitMovementFlag(MOVEMENTFLAG_FALLING);", body)
        # Feet to feet, not the combat-reach distance (review of 1139adb93).
        self.assertIn("in.distance3d = bot->GetExactDist(target);", body)
        self.assertIn("in.distance2d = bot->GetExactDist2d(target);", body)

    def test_deck_rules_are_the_ride_seams(self):
        # Review of 1139adb93 (highs 1 and 2): the approach and the on-deck check are the host ride seam's own.
        body = function(MOVE, "bool MovementAction::FollowOnTransport(Unit* target)")
        self.assertIn("in.botOnMasterDeck = masterPlatformObject && tbhost::ride::StandsOnDeck(bot, masterPlatformObject);", body)
        self.assertIn("if (masterPlatformObject && tbhost::ride::ApproachDeck(bot, masterPlatformObject))\n                return true;", body)
        seam = (ROOT / "forever/src/host/TbHostTransport.cpp").read_text()
        on_deck = function(seam, "bool StandsOnDeck(Player const* bot, WorldObject const* platform)")
        self.assertIn("SampleTransportDeckZ(bot, platform, deckZ)", on_deck)
        self.assertIn("ai::IsOnTransportDeck(hasDeckZ, bot->GetPositionZ(), deckZ, kMaxDeckZDiffYd)", on_deck)
        approach = function(seam, "bool ApproachDeck(Player* bot, WorldObject const* platform)")
        self.assertIn("FindBoardingPoint(bot, platform, p)", approach)
        # #577: far, the walk ends on the floor edge next to the deck, never on the navmesh answer for
        # the off-mesh deck point (which can be the polygon under the deck, or an approach point in the shaft).
        self.assertIn("FindDeckEdge(bot, p, edge)", approach)
        self.assertNotIn("PathGenerator", approach)
        self.assertIn("MovePoint(0, edge.x, edge.y, edge.z, /*generatePath=*/true)", approach)
        self.assertIn("MovePoint(0, p.x, p.y, p.z, /*generatePath=*/false)", approach)

    def test_the_walk_ends_on_the_floor_edge_next_to_the_deck(self):
        # #577: a path to a deck point at station-floor height can end on the polygon below (the tram
        # over its track trench, the lift over the shaft): bots walked off the floor and under it (z 2.6 / -0.7 / -11.5,
        # and z -2.5 under the Ironforge floor). The edge search walks toward the bot and stops at the first ground at
        # the deck's level.
        seam = (ROOT / "forever/src/host/TbHostTransport.cpp").read_text()
        edge = function(seam, "bool FindDeckEdge(Player const* bot, ai::DeckPoint const& deckPoint, ai::DeckPoint& out)")
        self.assertIn("ai::FindDeckEdgePoint(deckPoint.x, deckPoint.y, deckPoint.z,", edge)
        self.assertIn("kMaxDeckZDiffYd, floorAt, out", edge)
        self.assertIn("map->GetStaticHeight(bot->GetPhaseShift(), x, y, searchTop)", edge)
        self.assertIn("deckPoint.z + kMaxDeckZDiffYd + 0.5f", edge)
        self.assertIn("z <= INVALID_HEIGHT", edge)
        # The ride seam's own approach walks the same edge, and a refused edge fails the order as "no-path".
        tick = function(seam, "void TickRide(Player* bot, uint32_t diffMs)")
        self.assertIn("FindDeckEdge(bot, p, edge)", tick)
        self.assertIn('rs.outcome = ai::RideOrderResult(false, false, false, false, "no-path");', tick)
        self.assertNotIn("PathGenerator", seam)
        # The search itself (level band, ray misses, no floor in line) is pure and unit-tested in
        # tools/test_transport_follow_policy.cpp (TestDeckEdgePoint).
        policy = (ROOT / "ai/playerbot/policy/travel/TransportWaitPolicy.h").read_text()
        find = function(policy, "inline bool FindDeckEdgePoint(float deckX, float deckY, float deckZ, float botX, float botY, float band, FloorAt floorAt,")
        self.assertIn("std::fabs(floorZ - deckZ) <= band", find)
        self.assertIn("out.z = floorZ;", find)

    def test_clients_are_told_on_enter_and_exit(self):
        # Review of 1139adb93 (high 3): the core's transport enter and exit movement, as a vehicle seat is entered and left.
        body = function(MOVE, "bool MovementAction::FollowOnTransport(Unit* target)")
        board = body[body.index("TransportFollowStep::Board:"):body.index("TransportFollowStep::Leave:")]
        self.assertLess(board.index("AddPassenger("), board.index("LaunchMoveSpline("))
        self.assertIn("init.SetTransportEnter();", board)
        self.assertIn("init.DisableTransportPathTransformations();", board)
        leave = body[body.index("TransportFollowStep::Leave:"):]
        self.assertLess(leave.index("RemovePassenger(bot);"), leave.index("LaunchMoveSpline("))
        self.assertIn("init.SetTransportExit();", leave)

    def test_exit_path_is_planned_before_detaching(self):
        # #577: the deck is off the navmesh, so the way down is planned FROM the master (the reverse direction): the
        # incomplete answer's landing is the one straight step, and a refused plan must not become a walk after the
        # detach.
        body = function(MOVE, "bool MovementAction::FollowOnTransport(Unit* target)")
        leave = body[body.index("TransportFollowStep::Leave:"):]
        self.assertIn("PathGenerator path(target);", leave)
        self.assertIn("path.CalculatePath(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ())", leave)
        self.assertLess(leave.index("path.CalculatePath("), leave.index("RemovePassenger(bot);"))
        self.assertLess(leave.index("ExitLandingUsable("), leave.index("RemovePassenger(bot);"))
        # #577: the landing is also level with the master and with the deck; off the level, the
        # master's own spot is the straight step when he is within reach and level, else the bot holds aboard.
        self.assertIn("ExitLandingUsable(planned, noPath, points.size(),", leave)
        self.assertIn("landing.z - target->GetPositionZ(), landing.z - bot->GetPositionZ()", leave)
        self.assertLess(leave.index("ExitStepToMasterUsable("), leave.index("RemovePassenger(bot);"))
        self.assertIn("target->GetPositionZ() - bot->GetPositionZ()", leave)
        self.assertIn("HoldTransportFollow();", leave[leave.index("ExitStepToMasterUsable("):])
        self.assertIn("path.GetActualEndPosition()", leave)
        self.assertNotIn("path.GetPathType() == PATHFIND_NORMAL, points.size()", leave)
        self.assertIn("init.MovebyPath(walk);", leave)
        self.assertNotIn("init.MoveTo(", leave)
        # An incomplete plan walks the one straight step to its landing, not the master->bot path it came back with.
        self.assertIn("walk = { G3D::Vector3(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ()), landing };", leave)
        self.assertIn("walk.assign(points.rbegin(), points.rend());", leave)

    def test_an_off_deck_passenger_is_reseated_before_the_decision(self):
        # #577: a passenger attached +4.4 / -3.39 yd off the deck (a catch-up teleport that landed
        # while the lift moved) can neither board nor leave. The seam puts it back on the deck, or detaches it when the
        # hull has no deck surface there, before the follow decision reads the platform.
        body = function(MOVE, "bool MovementAction::FollowOnTransport(Unit* target)")
        self.assertIn("tbhost::ride::ResetPassengerOnDeck(bot, botPlatformObject);", body)
        self.assertLess(body.index("ResetPassengerOnDeck("), body.index("DecideTransportFollow(in)"))
        seam = (ROOT / "forever/src/host/TbHostTransport.cpp").read_text()
        reset = function(seam, "bool ResetPassengerOnDeck(Player* bot, WorldObject const* platform)")
        self.assertIn("bot->GetTransGUID() != platform->GetGUID()", reset)
        self.assertIn("ai::TransportFollowPolicy::PassengerOffDeck(bot->GetTransOffsetZ(), deckLocalZ, kMaxDeckZDiffYd)", reset)
        self.assertLess(reset.index("PassengerOffDeck("), reset.index("base->AddPassenger(bot, offset);"))
        self.assertIn("base->AddPassenger(bot, offset);", reset)
        self.assertIn("map->PlayerRelocation(bot, bot->GetPositionX(), bot->GetPositionY(), deckZ, bot->GetOrientation());", reset)
        # No deck surface under it: detach (the follow/catch-up recovers), never keep the offset.
        self.assertIn("ride-reseat-detached", reset)
        # The sample searches from above the deck, so an attach yards below it still finds the surface it belongs on.
        self.assertIn("SampleDeckZUnderBot(bot, platform, 0.5f, deckZ)", reset)
        deck_under = function(seam, "static bool SampleDeckZUnderBot(Player const* bot, WorldObject const* platform, float fromZPad, float& outDeckZ)")
        self.assertIn("std::max(botZ, platformZ) + kMaxDeckZDiffYd + fromZPad", deck_under)

    def test_the_hire_lands_on_an_aboard_masters_deck(self):
        # #577 item 3: a hirer on a deck gets the hire as a passenger where it stands, not a plain teleport onto a deck
        # the navmesh does not know; a vehicle seat waits instead (Vehicle::AddPassenger aborts).
        hire = (ROOT / "forever/src/host/hire/TbHireProvision.cpp").read_text()
        body = function(hire, "bool PlaceBesideHirer(Player* bot, Player* master, Pending const& pending)")
        self.assertIn("if (TransportBase* const deck = master->GetTransport())", body)
        self.assertIn("tbhost::ride::AttachPassengerOnDeck(bot, platform)", body)
        self.assertIn("bot->GetTransport() == deck", body)
        self.assertIn("(no deck)", body)
        attach = function((ROOT / "forever/src/host/TbHostTransport.cpp").read_text(),
                          "bool AttachPassengerOnDeck(Player* bot, WorldObject const* platform)")
        self.assertIn("found.base->AddPassenger(bot, found.base->GetPositionOffsetTo(onDeckPoint));", attach)
        self.assertIn("kMaxAttachReseatYd", attach)
        self.assertIn("map->PlayerRelocation(bot, onDeckPoint.GetPositionX(), onDeckPoint.GetPositionY(), deckZ, bot->GetOrientation());", attach)
        self.assertIn("ai::IsOnTransportDeck(true, bot->GetPositionZ(), deckZ, kMaxDeckZDiffYd)", attach)

    def test_beside_is_not_swallowed_by_a_z_gap(self):
        # #577 item 4: 30 yd on the same map is not "beside" when the bot stands yards below (a lift landing under the
        # deck); the placement happens again.
        hire = (ROOT / "forever/src/host/hire/TbHireProvision.cpp").read_text()
        body = function(hire, "bool PlaceBesideHirer(Player* bot, Player* master, Pending const& pending)")
        self.assertIn("ai::TransportFollowPolicy::BesideHirer(bot->GetMap() == master->GetMap(),", body)
        self.assertIn("bot->GetPositionZ() - master->GetPositionZ()", body)
        self.assertNotIn("bot->IsWithinDist(master, 30.0f)", body)

    def test_a_hire_landing_off_the_masters_level_is_not_used(self):
        # #577 item 3 (live: hires frozen at z 79.85/80.51 under a hirer at 85.4): a close point over a lift shaft resolves
        # to the floor below, so a landing more than the deck band off the hirer's level falls back to the hirer's own spot.
        hire = (ROOT / "forever/src/host/hire/TbHireProvision.cpp").read_text()
        body = function(hire, "bool PlaceBesideHirer(Player* bot, Player* master, Pending const& pending)")
        self.assertIn("kHireLandingLevelBandYd", body)
        self.assertIn("if (std::fabs(z - master->GetPositionZ()) > kHireLandingLevelBandYd)", body)
        self.assertLess(body.index("kHireLandingLevelBandYd"), body.index("WorldLocation const landing"))
        self.assertIn("x = master->GetPositionX();", body)
        self.assertIn("z = master->GetPositionZ();", body)

    def test_a_summon_does_not_land_on_a_moving_platform(self):
        # #577 item 3: `.bot summon` and the summon service plan a landing from the master's position; a master on a
        # moving deck has no walkable landing beside it, so the teleport is refused, not made onto the deck or the shaft.
        h4 = (ROOT / "forever/src/host/TbH4.cpp").read_text()
        tele = function(h4, "TeleportResult TeleportBotNextTo(Player* source, Player* dest, bool revive, Rec& rec,")
        self.assertIn("if (dest->GetTransport())", tele)
        self.assertIn('"dest-aboard"', tele)
        self.assertLess(tele.index('"dest-aboard"'), tele.index("source->TeleportTo("))
        summon = (ROOT / "forever/src/host/TbHostSummon.cpp").read_text()
        request = function(summon, "PlayerConvenience::SummonOutcome PlayerConvenience::Request(")
        self.assertIn("if (origin->GetTransport())", request)
        self.assertIn('"master-aboard"', request)
        self.assertLess(request.index('"master-aboard"'), request.index("TeleportBotNextTo("))

    def test_the_host_catch_up_stands_down_for_an_aboard_master(self):
        # #577 item 3: the engine catch-up already stands down while the owner rides (PlayerbotAI.cpp `carried`); the
        # host catch-up's teleport would land on the deck (or in the shaft), so it brakes too.
        mgr = (ROOT / "forever/src/TbBotMgr.cpp").read_text()
        self.assertIn('else if (master->GetTransport())\n            reason = "master aboard";', mgr)
        self.assertLess(mgr.index('reason = "master aboard";'), mgr.index("me->TeleportTo(master->GetWorldLocation())"))

    def test_approach_only_in_the_boarding_window(self):
        # Review of 05d514bec (high): no walk toward a deck that has left its stop; a walk under way is stopped.
        seam = (ROOT / "forever/src/host/TbHostTransport.cpp").read_text()
        approach = function(seam, "bool ApproachDeck(Player* bot, WorldObject const* platform)")
        self.assertIn("FoundTransport const found = FindByGuid(bot->GetMap(), platform->GetGUID());", approach)
        gate = approach[approach.index("if (!found.base || !found.stopped)"):]
        self.assertLess(gate.index("StopMoving();"), gate.index("return false;"))
        self.assertLess(approach.index("!found.stopped"), approach.index("if (bot->isMoving())\n        return true;"))

    def test_approach_is_judged_by_the_boarding_point(self):
        # Review of a56efce9f (medium): the approach is measured from the platform's boarding point, not the master;
        # the deck is sampled by the ride's own boarding-point search, only while the bot stands.
        body = function(MOVE, "bool MovementAction::FollowOnTransport(Unit* target)")
        self.assertIn("in.deckPointFound = !in.approachUnderWay && tbhost::ride::HasBoardingPoint(bot, masterPlatformObject);", body)
        self.assertIn("in.heightGap = std::fabs(bot->GetPositionZ() - target->GetPositionZ());", body)
        self.assertLess(body.index("HasBoardingPoint("), body.index("DecideTransportFollow(in)"))
        seam = (ROOT / "forever/src/host/TbHostTransport.cpp").read_text()
        self.assertIn("return bot && platform && FindBoardingPoint(bot, platform, p);",
                      function(seam, "bool HasBoardingPoint(Player const* bot, WorldObject const* platform)"))
        policy = (ROOT / "runtime/policy/movement/TransportFollowPolicy.h").read_text()
        decide = policy[policy.index("if (!in.masterAboard)"):]
        aboard = decide[decide.index("if (in.botOnMasterDeck)"):]
        # Boarding comes before any distance gate, and the master's 3D distance gates only the step off.
        self.assertNotIn("in.distance3d", aboard)


    def test_board_only_on_a_modeled_deck_in_the_boarding_window(self):
        # Review of 87349867f (medium): a platform without a collision model answers its origin height as the deck, so
        # the on-deck check refuses it first; and Board asks the ride's own window (stopped, within the board reach).
        seam = (ROOT / "forever/src/host/TbHostTransport.cpp").read_text()
        on_deck = function(seam, "bool StandsOnDeck(Player const* bot, WorldObject const* platform)")
        self.assertLess(on_deck.index("if (!bot || !go || !go->m_model)\n        return false;"),
                        on_deck.index("SampleTransportDeckZ("))
        window = function(seam, "bool BoardingWindow(Player const* bot, WorldObject const* platform, bool& stopped, float& distanceToPlatform)")
        self.assertIn("stopped = found.stopped;", window)
        self.assertIn("return kMaxBoardReachYd;", function(seam, "float MaxBoardReachYd()"))
        body = function(MOVE, "bool MovementAction::FollowOnTransport(Unit* target)")
        self.assertIn("tbhost::ride::BoardingWindow(bot, masterPlatformObject, in.platformStopped, in.distanceToPlatform);", body)
        self.assertIn("in.maxBoardRange = tbhost::ride::MaxBoardReachYd();", body)
        self.assertLess(body.index("BoardingWindow("), body.index("DecideTransportFollow(in)"))
        policy = (ROOT / "runtime/policy/movement/TransportFollowPolicy.h").read_text()
        self.assertIn("return BoardingWindowOpen(in) ? TransportFollowStep::Board : TransportFollowStep::Wait;", policy)

    def test_the_deck_sample_is_reused_while_nothing_moved(self):
        # Review of 87349867f (low): ~530 ray casts per sample, asked every follow tick while a bot waits.
        seam = (ROOT / "forever/src/host/TbHostTransport.cpp").read_text()
        find = function(seam, "bool FindBoardingPoint(Player const* bot, WorldObject const* transportObj, ai::DeckPoint& out)")
        self.assertIn("ai::TransportFollowPolicy::DeckSampleReusable(", find)
        self.assertIn("memo.stopped == stopped", find)
        self.assertLess(find.index("DeckSampleReusable("), find.index("SampleBoardingPoint(bot, transportObj, memo.point)"))

class TransportFollowHolds(unittest.TestCase):
    def test_waits_hold_and_consume_the_follow_step(self):
        # Review of 3cd066baa: a wait, a refused approach and a refused exit used to return false, and Follow() then ran
        # the core follow, which checks neither transports nor a falling target. They now stop and return true.
        body = function(MOVE, "bool MovementAction::FollowOnTransport(Unit* target)")
        wait = body[body.index("TransportFollowStep::Wait:"):body.index("TransportFollowStep::Approach:")]
        self.assertIn("HoldTransportFollow();\n            return true;", wait)
        approach = body[body.index("TransportFollowStep::Approach:"):body.index("TransportFollowStep::Board:")]
        self.assertIn("HoldTransportFollow();\n            return true;", approach)
        leave = body[body.index("TransportFollowStep::Leave:"):]
        self.assertLess(leave.index("HoldTransportFollow();"), leave.index("RemovePassenger(bot);"))
        hold = function(MOVE, "void MovementAction::HoldTransportFollow()")
        self.assertIn("FOLLOW_MOTION_TYPE", hold)
        self.assertIn("bot->StopMoving();", hold)
        follow = MOVE[MOVE.index("if (FollowOnTransport(target))"):][:60]
        self.assertIn("return true;", follow)


if __name__ == "__main__":
    unittest.main()
