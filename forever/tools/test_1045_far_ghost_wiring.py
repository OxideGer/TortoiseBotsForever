"""Wiring pins for #1045: a released member whose corpse lies far from the lead bot is raised and teleported to it.

tools/test_dungeon_run_policy.cpp (TestFarGhostIsRaisedAndBroughtNotLeftToRunBack) proves the rule. The pins here prove
the two places no standalone test can run: the policy asks FarGhostRaise before the far return in the tick, and the
glue carries Run::ghostRescues out for it (raise where the ghost stands, then the one teleport path).

Run: python3 -m unittest forever/tools/test_1045_far_ghost_wiring.py
"""
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent


def text(rel):
    return (ROOT / rel).read_text()


class FarGhostWiring(unittest.TestCase):
    def test_the_policy_raises_a_far_ghost_before_the_far_return(self):
        policy = text("runtime/DungeonRunPolicy.h")
        call = policy.index("    FarGhostRaise(r, f);")
        self.assertLess(call, policy.index("if (FarReturnTick(r, f, dt, order))", call - 200))
        start = policy.index("inline bool FarGhostRaise(")
        rule = policy[start:policy.index("// A full party's wipe (every member dead", start)]
        self.assertIn("!f.reviveRouteReturn || !f.players.empty()", rule)
        self.assertIn("EngagedPlanBoss(r, f)", rule)
        self.assertIn("r.ghostRescues.push_back(name)", rule)
        # who the rescue owns: far non-sentinel dead bodies of a bot-only party (an unread member slot defers), tries left
        owned = policy[policy.index("inline std::vector<std::string> FarRescueOwned("):start]
        self.assertIn("f.unreadMemberSlots != 0", owned)
        self.assertIn("f.raid.on", owned)
        self.assertIn("corpseYd <= kReviveBringOutYd || corpseYd >= kFarGhostSentinelYd", owned)
        self.assertIn("FarRescueTriesLeft(r, name)", owned)
        self.assertIn("inline bool FarRescueTriesLeft(", policy)

    def test_the_glue_raises_and_teleports_the_named_ghosts(self):
        glue = text("forever/src/host/run/TbRun.cpp")
        self.assertIn("ApplyGhostRescues(rec, nowMs);", glue)
        body = glue[glue.index("void ApplyGhostRescues("):glue.index("// Issue #139: the live run of a party.")]
        self.assertIn("bot->ResurrectPlayer(1.0f, false);", body)
        self.assertIn("h4::TeleportBotNextTo(bot, lead, false, line, nullptr, false, false, true)", body)
        self.assertIn("BotMgr::Instance().IsBot(bot->GetGUID())", body)
        # the far ghost is raised BY the teleport (a refused teleport leaves ghost and corpse), not marked as a practice revive
        far = body[body.index("bool const far ="):body.index("bot->ResurrectPlayer(1.0f, false);")]
        self.assertIn("        if (far)\n        {", far)  # the branch itself, not a stub
        self.assertIn("!rec.run.wipeReturnOwed && !rec.run.wipeReturnDue", far)
        self.assertIn("h4::TeleportBotNextTo(bot, lead, true, line, nullptr, false, false, true, false, false)", far)
        self.assertNotIn("ResurrectPlayer", far)
        # another copy of the lead bot's dungeon is skipped before any raise
        self.assertLess(body.index("bot->GetInstanceId() != lead->GetInstanceId()"), body.index("bot->ResurrectPlayer(1.0f, false);"))

    def test_the_party_revive_leaves_a_body_the_rescue_owns(self):
        orders = text("forever/src/host/run/TbRunOrders.cpp")
        owns = orders[orders.index("bool FarRescueOwnsBody("):orders.index("// `revive party`: every dead bot releases")]
        for needle in ("!ctx.fromRun || !ctx.runRec || !ctx.commander.IsEmpty() || !sPlayerbotAIConfig.dungeonRunReviveRouteReturn",
                       "run.wipeReturnOwed || run.wipeReturnDue", "group->isRaidGroup()", "!BotMgr::Instance().IsBot(slot.guid)",
                       "bot->FindMap() != lead->FindMap()", "DungeonRun::kReviveBringOutYd", "DungeonRun::FarRescueTriesLeft(run, bot->GetName())"):
            self.assertIn(needle, owns)
        body = orders[orders.index("OrderAnswer DoReviveParty("):]
        body = body[:body.index("batch.Add(bot, \"release\", true, false);")]
        self.assertIn("if (bot->IsBeingTeleported() || FarRescueOwnsBody(ctx, party, bot))", body)

    def test_the_teleport_marks_a_practice_revive_only_when_asked(self):
        h4 = text("forever/src/host/TbH4.cpp")
        self.assertIn("if (revive && markPractice)", h4)
        self.assertIn("bool joinDestParty = false, bool markPractice = true);", text("forever/src/host/TbH4.h"))


if __name__ == "__main__":
    unittest.main()
