"""#947 pinned where the glue lives (a host file with a Player cannot be a standalone test).

Maraudon step 13: a hit healer ran 27 yd to a spot 16.6 yd from a skipped pack, inside its wake range, and the pack joined the fight. The
run's pull hold also let the healer go while the tank was still walking in, and the freed healer trailed the tank off the stand.

(a) The pull healer's hold is let go for reach or sight only once the pull has landed: a living attacker of the tank within its melee range
    (the core's IsWithinMeleeRange), not the tank's own combat (it starts at the tag, the farthest point).
(b) MovementAction::Flee does not send a hit bot to a group member when the way there (PoolFleePathWakes along the navmesh path, the line when there is none) or the spot MoveNear lands
    on (MoveNear's veto argument) wakes an unpulled pack (IdleMobVeto::Wakes), the veto the step-away and the lead-trail flee use; the flee
    then goes on to the step-away. Every group in a dungeon or raid map, not only a run's.
The kill-target half of the issue is #954 (PackSafeKillPolicy); this change does not touch it.
"""
import pathlib
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
ORDERS = (ROOT / "forever/src/host/TbOrders.cpp").read_text()
POLICY = (ROOT / "runtime/DungeonRunPolicy.h").read_text()
MOVEMENT = (ROOT / "ai/playerbot/strategy/actions/MovementActions.cpp").read_text()


def body(text, start, end):
    i = text.index(start)
    return text[i:text.index(end, i + len(start))]


class Flee947WiringTest(unittest.TestCase):
    def test_held_healer_is_kept_until_the_pull_lands(self):
        supervise = body(ORDERS, "void SuperviseRunPullHealer(Player* bot, PlayerbotAI* ai)", "\n}\n")
        self.assertIn("DungeonRun::PullHoldHealerKeep(yd, sight, pullLanded)", supervise)
        self.assertIn("tank->getAttackers()", supervise)
        self.assertIn("tank->IsWithinMeleeRange(attacker)", supervise)
        self.assertNotIn("IsInCombat()", supervise)
        self.assertNotIn("PullHoldHealerStillHeld(", supervise)
        keep = body(POLICY, "inline bool PullHoldHealerKeep(", "\n}\n")
        self.assertIn("!pullLanded ||", keep)

    def test_flee_to_a_member_refuses_a_way_or_spot_that_wakes_a_pack(self):
        flee = body(MOVEMENT, "bool MovementAction::Flee(Unit *target)", "// Back off the way the group came")
        walk = flee.index("ai::PoolFleePathWakes(")
        self.assertIn("getPathStepFrom(WorldPosition(bot), bot)", flee[:walk])
        near = flee.index("succeeded = MoveNear(fleeTarget, sPlayerbotAIConfig.contactDistance, memberVeto);")
        self.assertLess(walk, near)
        self.assertIn("fleeTarget = nullptr;", flee[walk:near])
        self.assertIn("instanceMap->IsDungeon()", flee[:near])
        # r2: the path check is throttled after a refusal, sleepers are picked by the walk's length, the path is read to the member.
        self.assertIn("ai::PoolFleeMemberBackedOff(fleeMovement.memberFleeRefusedMs, nowMs, fleeMovement.memberFleeRefusedKey,", flee[:walk])
        self.assertEqual(flee.count("fleeTarget && instanceMap && instanceMap->IsDungeon()"), 1)   # one block: the backoff and the veto
        self.assertIn("memberVeto->Saturated() ||", flee[:near])
        self.assertIn("fleeMovement.memberFleeRefusedMs = nowMs ? nowMs : 1;", flee[walk:near])
        self.assertIn("ai::PoolFleeWalkLength(pathPoints,", flee[:walk])
        self.assertLess(flee.index("ai::PoolFleeWalkLength("), flee.index("memberVetoStore.emplace("))
        self.assertIn("memberFleeRefusedMs", (ROOT / "ai/playerbot/strategy/values/LastMovementValue.h").read_text())
        flee_mgr = (ROOT / "ai/playerbot/FleeManager.cpp").read_text()
        self.assertIn("truncated = PoolFleeKeepNearest(relevant,", flee_mgr)   # the 16 nearest are kept; Saturated() only when a relevant one was cut
        self.assertLess(flee_mgr.index("PoolFleeMobInReach(toBot, radius, stepLength)"), flee_mgr.index("PoolFleeKeepNearest(relevant,"))
        move_near = body(MOVEMENT, "bool MovementAction::MoveNear(WorldObject* target, float distance, IdleMobVeto const* veto)", "\n}\n")
        self.assertIn("veto && veto->Wakes(x, y)", move_near)
        self.assertLess(move_near.index("veto->Wakes(x, y)"), move_near.index("MoveTo(target->GetMapId(), x, y, z)"))

    def test_rest_refusal_in_combat_is_named(self):
        # mara-9: a rest refused for a bot still in combat is named, so the policy sends it again shortly (kRestCombatRetryMs).
        for cond in ("self", "member", "attackers"):
            self.assertIn('return "fail:rest-in-combat:%s";' % cond, ORDERS)
        self.assertIn('answer.find("rest-in-combat")', POLICY)
        self.assertIn("kRestCombatRetryMs", POLICY)


if __name__ == "__main__":
    unittest.main()
