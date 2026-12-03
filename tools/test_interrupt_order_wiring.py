"""Wiring pins for the run-level interrupt order (issue #783).

The rules are pure and tested in tools/test_interrupt_rotation_policy.cpp. These pins prove the live path feeds them:
the key ships off and reloads with the run keys, the plan loader reads `interrupt_spells`, the interrupt value consults
the plan and the hand rows behind the key, and the run records a rotation kick in its event ring.

Run: python3 -m unittest tools/test_interrupt_order_wiring.py
"""
import pathlib
import re
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]
CONFIG_H = (ROOT / "ai/playerbot/PlayerbotAIConfig.h").read_text()
CONFIG_CPP = (ROOT / "ai/playerbot/PlayerbotAIConfig.cpp").read_text()
CONF = (ROOT / "forever/conf/aiplayerbot.conf.dist").read_text()
PLAN_POLICY = (ROOT / "ai/playerbot/DungeonPlanPolicy.h").read_text()
PLAN_MGR = (ROOT / "ai/playerbot/DungeonPlanMgr.cpp").read_text()
VALUE = (ROOT / "ai/playerbot/strategy/values/InterruptTargetValue.cpp").read_text()
ROTATION = (ROOT / "ai/playerbot/policy/combat/InterruptRotationPolicy.h").read_text()
RUN = (ROOT / "forever/src/host/run/TbRun.cpp").read_text()
RUN_PLAN = (ROOT / "forever/src/host/run/TbRunPlan.h").read_text()
MIGRATION = (ROOT / "data/sql/world/20261203120000_world.sql").read_text()
FOREVER_SQL = (ROOT / "forever/sql/world/2026_12_03_00_tortoisebots_plan_interrupt_spells.sql").read_text()


def brace_body(text, signature):
    start = text.index(signature)
    open_brace = text.index("{", start)
    depth = 0
    for i in range(open_brace, len(text)):
        if text[i] == "{":
            depth += 1
        elif text[i] == "}":
            depth -= 1
            if depth == 0:
                return text[open_brace:i + 1]
    raise AssertionError("unbalanced braces after %s" % signature)


class InterruptOrder(unittest.TestCase):
    def test_the_key_ships_off_and_reloads(self):
        self.assertIn("bool dungeonRunInterruptOrder = false;", CONFIG_H)
        self.assertIn('config.GetBoolDefault("AiPlayerbot.DungeonRunInterruptOrder", false)', CONFIG_CPP)
        self.assertIn("\nAiPlayerbot.DungeonRunInterruptOrder = 0\n", CONF)
        self.assertIn('config.GetBoolDefault("AiPlayerbot.DungeonRunInterruptOrder", false)',
                      brace_body(CONFIG_CPP, "void PlayerbotAIConfig::LoadDungeonRunKeys()"))

    def test_the_plan_carries_the_list(self):
        self.assertIn("std::vector<std::uint32_t> interruptSpells;", PLAN_POLICY)
        self.assertIn("bool SetInterruptSpells(const std::string& planName, const std::string& text,", PLAN_POLICY)
        self.assertIn("`interrupt_spells`", PLAN_MGR)
        self.assertIn("SetInterruptSpells(plan, fields[6].GetString(), spellsError)", PLAN_MGR)
        # The reload revision compares the same columns the startup load reads.
        self.assertIn('"`plan`, `map`, `cc_priority`, `cc_always`, `kill_first`, `cc_never`, `interrupt_spells`"',
                      PLAN_MGR)
        self.assertIn("ADD COLUMN `interrupt_spells` varchar(255) NOT NULL DEFAULT '''' AFTER `cc_never`", MIGRATION)
        # ForeverCore's updater applies its own copy; it is idempotent like every file in that folder.
        self.assertIn("ADD COLUMN `interrupt_spells` varchar(255) NOT NULL DEFAULT '''' AFTER `cc_never`", FOREVER_SQL)
        self.assertIn("information_schema.COLUMNS", FOREVER_SQL)

    def test_the_value_reads_the_key_plan_hand_rows_and_run(self):
        self.assertIn('#include "playerbot/policy/combat/InterruptRotationPolicy.h"', VALUE)
        self.assertIn('#include "host/run/TbRunPlan.h"', VALUE)
        self.assertIn("bool const orderOn = sPlayerbotAIConfig.dungeonRunInterruptOrder;", VALUE)
        self.assertIn("TortoiseBots::run::PlanOfMember(bot)", VALUE)
        self.assertIn("ReadHandInterruptRows(", VALUE)
        self.assertIn("MustInterruptCast(handRowForCaster, handRowListed, planListed)", VALUE)
        self.assertIn("InterruptTargetTierFor(orderOn, priority, listedCast, claimed, offLimits)", VALUE)
        self.assertIn("InterruptRotationRegistry::RankOf(", VALUE)
        self.assertIn("InterruptRotationRegistry::NoteListedCast(", VALUE)
        self.assertIn("InterruptBackupDue(orderOn, true, rank, castAge)", VALUE)
        self.assertIn("TortoiseBots::run::NoteInterrupt(bot, interruptId, listed->GetEntry(), rank);", VALUE)
        # The tier selector keeps the old rule as the key-off branch.
        self.assertIn(": InterruptTargetTier(priorityCast, claimedByOther, offLimits);", ROTATION)

    def test_the_run_exposes_its_plan_and_the_event(self):
        self.assertIn("ai::DungeonPlan const* PlanOfMember(Player* member);", RUN_PLAN)
        self.assertIn("void NoteInterrupt(Player* caster, std::uint32_t spellId, std::uint32_t targetEntry, int rank);",
                      RUN_PLAN)
        body = brace_body(RUN, "ai::DungeonPlan const* PlanOfMember(Player* member)")
        self.assertIn("rec->leader == guid || rec->bound.count(guid)", body)
        self.assertIn("return rec->run.plan;", body)
        note = brace_body(RUN, "void NoteInterrupt(Player* caster, uint32 spellId, uint32 targetEntry, int rank)")
        self.assertIn('Note(*rec, GameTime::GetGameTimeMS(), "interrupt", int32(rec->run.step), why);', note)

    def test_the_backup_delay_is_short_and_bounded(self):
        m = re.search(r"kInterruptBackupDelayMs\s*=\s*(\d+);", ROTATION)
        self.assertIsNotNone(m)
        self.assertGreaterEqual(int(m.group(1)), 1000)
        self.assertLessEqual(int(m.group(1)), 3000)
        self.assertIn("return orderOn && listedCast && rank == 1 && castAgeMs != kInterruptNoAge &&", ROTATION)


if __name__ == "__main__":
    unittest.main()
