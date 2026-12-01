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
        self.assertLess(leave.index("botPlatform->RemovePassenger(bot);"), leave.index("MovePoint("))

    def test_safe_step_off_inputs(self):
        body = function(MOVE, "bool MovementAction::FollowOnTransport(Unit* target)")
        self.assertIn("in.masterFalling = target->HasUnitMovementFlag(MOVEMENTFLAG_FALLING);", body)
        self.assertIn("in.stepOnDistance = kTransportStepOnDistance;", body)


if __name__ == "__main__":
    unittest.main()
