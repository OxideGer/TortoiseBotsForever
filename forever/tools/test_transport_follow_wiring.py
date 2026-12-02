#!/usr/bin/env python3
"""Wiring of the follow step onto transports (#577; runtime/policy/movement/TransportFollowPolicy.h).

The pure decision has its own standalone test (tools/test_transport_follow_policy.cpp). These checks pin the core-side
choices that test cannot see (review of 666975d9f): both ForeverCore platform implementations count and a vehicle seat
does not, and the bot boards and leaves without any relocation or teleport, as the host ride seam does.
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
        self.assertLess(leave.index("botPlatform->RemovePassenger(bot);"), leave.index("init.MovebyPath(points);"))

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
        self.assertIn("ai::IsApproachPathUsable(", approach)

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
        # Review of 05d514bec (medium): a failed path must not become a straight walk after the bot left the platform.
        body = function(MOVE, "bool MovementAction::FollowOnTransport(Unit* target)")
        leave = body[body.index("TransportFollowStep::Leave:"):]
        self.assertLess(leave.index("path.CalculatePath("), leave.index("RemovePassenger(bot);"))
        self.assertLess(leave.index("ExitPathUsable("), leave.index("RemovePassenger(bot);"))
        self.assertIn("path.GetPathType() == PATHFIND_NORMAL", leave)
        self.assertIn("init.MovebyPath(points);", leave)
        self.assertNotIn("init.MoveTo(", leave)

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
