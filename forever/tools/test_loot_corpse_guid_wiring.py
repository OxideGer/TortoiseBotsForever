#!/usr/bin/env python3
"""Wiring pins for a loot row of a trash unit: its corpse is found by the unit's plan spawn, not by its spawn point.

A loot row names a unit by entry and point (the unit's spawn). The loot task's own search looks for a corpse of that entry
within about 5 yd of the point, so a unit that walked into another group's fight and died elsewhere was never found and the
run paused. The rule is pure (runtime/DungeonRunPolicy.h kLootCorpsePartyYd / LootCorpseByGuid / LootOrderText, exercised
in tools/test_dungeon_run_policy.cpp) and the read is the facts glue's (TbRunFactsPure.h ReadStepFacts and
TbRunFacts.cpp StepUnitSpawn, exercised in forever/tools/test_run_facts.cpp); these checks pin the wiring:

  * the read runs on a loot row only, and never over a corpse the run already remembers for the entry;
  * only a loaded, dead unit fills the handle and place (a living unit, a body gone or no spawn row read none);
  * the glue finds the unit by the spawn of the row's entry nearest its point (the task's own 5 yd match);
  * both loot-order call sites hand the facts to the order, which prefers the remembered corpse and falls back to the
    row's entry@point search when the body is farther than kLootCorpsePartyYd from the lead bot or than the looter's own
    reach (AiPlayerbot.ReactDistance, the host's too-far limit);
  * an answer that the row's own corpse is gone, empty or out of the looter's reach (the act, or a refused guid) drops
    that guid for the step, so the plan's own entry@point target is tried instead of pausing on a corpse that holds nothing;
  * a bot with no loot view of the corpse answers on the loot rules, never as an emptied corpse: only a corpse whose loot
    is all taken rejects the guid, and the other answer keeps it for the next bot.

Run: python3 -m unittest forever/tools/test_loot_corpse_guid_wiring.py
"""
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
POLICY = (ROOT / "runtime" / "DungeonRunPolicy.h").read_text()
TASKS = (ROOT / "forever" / "src" / "host" / "run" / "TbRunTasks.cpp").read_text()
FACTS_PURE = (ROOT / "forever" / "src" / "host" / "run" / "TbRunFactsPure.h").read_text()
FACTS_GLUE = (ROOT / "forever" / "src" / "host" / "run" / "TbRunFacts.cpp").read_text()


def function_body(source, signature_regex):
    m = re.search(signature_regex, source)
    assert m, f"function not found: {signature_regex}"
    start = source.index("{", m.end())
    depth = 0
    for i in range(start, len(source)):
        if source[i] == "{":
            depth += 1
        elif source[i] == "}":
            depth -= 1
            if depth == 0:
                return source[start:i + 1]
    raise AssertionError("unbalanced braces")


class LootCorpseGuidWiring(unittest.TestCase):
    def test_radius_constant_is_the_sane_party_distance(self):
        m = re.search(r"constexpr float kLootCorpsePartyYd = ([0-9.]+)f;", POLICY)
        self.assertIsNotNone(m, "kLootCorpsePartyYd is not declared")
        self.assertGreater(float(m.group(1)), 0.0)
        self.assertLessEqual(float(m.group(1)), 150.0, "the loot carrier must stay inside AiPlayerbot.ReactDistance (150)")

    def test_the_decision_is_a_loot_row_a_dead_unit_and_a_near_body(self):
        body = function_body(POLICY, r"inline bool LootCorpseByGuid\(const Run& r, const Facts& f, const PlanStep& s,\s*const std::string& bot\)")
        self.assertIn("s.kind != PlanStepKind::Loot", body)
        self.assertIn("f.lootCorpseRead", body)
        self.assertIn("f.lootCorpseGuid", body)
        self.assertIn("ai::PlanDistance(f.lootCorpseX, f.lootCorpseY, f.lootCorpseZ, f.leadX, f.leadY, f.leadZ)", body)
        self.assertIn("> kLootCorpsePartyYd", body)
        self.assertIn("f.lootCorpseGuid == r.lootCorpseRejectedGuid", body, "a corpse the step answered gone or empty must not win again")
        # the bot the order names must be able to take it (the host refuses a target beyond AiPlayerbot.ReactDistance)
        self.assertIn("f.moveReachYd", body)
        self.assertIn("for (const MemberFact& m : f.members)", body)
        self.assertIn("m.name == bot", body)
        self.assertIn("<= f.moveReachYd", body)

    def test_the_order_prefers_the_remembered_corpse_and_the_fact_by_guid(self):
        body = function_body(POLICY, r"inline std::string LootOrderText\(Run& r, const PlanStep& s, const std::string& bot, const Facts& f\)")
        self.assertIn("r.corpses.find(s.entry)", body)
        self.assertIn("else if (LootCorpseByGuid(r, f, s, bot))", body)
        self.assertIn("GuidArg(guid)", body)
        self.assertIn("EntryArg(s.entry, s.x, s.y, s.z)", body, "the row's spawn search must stay the fallback")
        # the remembered corpse (a boss down) comes first: the row's own read only fills when no mark exists
        self.assertLess(body.index("r.corpses.find(s.entry)"), body.index("LootCorpseByGuid(r, f, s, bot)"))

    def test_a_gone_or_empty_corpse_is_rejected_and_the_plan_point_is_tried(self):
        body = function_body(POLICY, r"inline void LootCorpseRejected\(Run& r, const PlanStep& s, const std::string& answer\)")
        self.assertIn("r.lootCorpseRejectedGuid = r.lootOrderCorpseGuid", body)
        self.assertIn("r.lootOrderCorpseGuid = 0", body)
        self.assertIn("r.lootTried.clear()", body, "another corpse is another walk: every bot is asked for it")
        self.assertIn("r.orderSent = false", body)
        self.assertIn("EnterPhase(r, Phase::Begin)", body)
        task = function_body(POLICY, r"inline void TaskStep\(Run& r, const Facts& f, const PlanStep& s, std::string& order\)")
        self.assertIn("r.lootOrderCorpseGuid && LootCorpseUnusableText(f.taskText)", task, "the task's own answer is read")
        self.assertIn("LootCorpseRejected(r, s, f.taskText)", task)
        refused = function_body(POLICY, r"inline void OrderRefused\(")
        self.assertIn("r.lootOrderCorpseGuid && LootCorpseUnusableText(answer)", refused, "a refused guid is read too")
        self.assertIn("LootCorpseRejected(r, *s, answer)", refused)
        unusable = function_body(POLICY, r"inline bool LootCorpseUnusableText\(const std::string& text\)")
        self.assertIn("kLootEmptyText", unusable, "an emptied corpse")
        self.assertIn("kLootGuidGoneText", unusable, "a guid that no longer resolves")
        self.assertIn("kLootTooFarText", unusable, "a body out of the looter's reach is no target either")
        self.assertNotIn("kLootRightsText", unusable, "another member's turn says nothing about the corpse's contents")

    def test_a_missing_loot_view_is_not_an_empty_corpse(self):
        body = function_body(TASKS, r"ActResult BeginLootAct\(")
        no_view = body.index("if (!loot)")
        exhausted = body.index("if (loot->isLooted())")
        self.assertLess(no_view, exhausted, "the missing view is its own answer")
        self.assertIn("LootRightsText()", body[no_view:exhausted],
            "a bot without a loot view answers on the loot rules: the next bot may still take the corpse")
        self.assertNotIn("LootEmptyText()", body[no_view:exhausted],
            "the empty text is the party's proof that the corpse's loot is taken")
        tail = body[exhausted:]
        self.assertLess(tail.index("LootEmptyText()"), tail.index("This corpse has "),
            "only an exhausted corpse says empty; every other case keeps the loot rules' answer")

    def test_both_loot_orders_pass_the_facts(self):
        task = function_body(POLICY, r"inline void TaskStep\(Run& r, const Facts& f, const PlanStep& s, std::string& order\)")
        self.assertIn("LootOrderText(r, s, bot, f)", task)
        ffa = function_body(POLICY, r"inline bool LootFfaStep\(Run& r, const Facts& f, const PlanStep& s, std::string& order\)")
        self.assertIn("LootOrderText(r, s, f.carrier, f)", ffa)

    def test_the_read_runs_on_a_loot_row_and_never_over_a_remembered_corpse(self):
        body = function_body(FACTS_PURE, r"inline void ReadStepFacts\(")
        self.assertIn("if (step->kind == ai::PlanStepKind::Loot && ownStep && !run.corpses.count(step->entry))", body)
        self.assertIn("if (w.StepUnitSpawn(*step, unit))", body)
        self.assertIn("if (unit.loaded && !unit.alive)", body, "only a loaded, dead unit is a corpse")
        self.assertIn("f.lootCorpseGuid = unit.handle;", body)
        self.assertIn("f.lootCorpseX = unit.x;", body)

    def test_a_world_that_cannot_answer_reads_nothing(self):
        m = re.search(r"virtual bool StepUnitSpawn\(ai::PlanStep const& /\*step\*/, BossSpawnObs& /\*out\*/\) \{ return false; \}", FACTS_PURE)
        self.assertIsNotNone(m, "StepUnitSpawn must default to 'not known' (no build of the facts half can guess a spawn)")

    def test_the_glue_finds_the_spawn_nearest_the_rows_point(self):
        body = function_body(FACTS_GLUE, r"uint32 LootSpawnOfStep\(Ctx& c, ai::PlanStep const& step\)")
        self.assertIn("SpawnsOfEntryOnMap(c.map, step.entry)", body)
        self.assertIn("tasks::kEntrySearchYd", body, "the same match the by-entry loot search makes")
        self.assertIn("ai::PlanDistance(spawn.x, spawn.y, spawn.z, step.x, step.y, step.z)", body)
        self.assertIn("spawn.spawnId < best", body, "equal distances keep the lowest spawn id (deterministic)")

    def test_the_glue_returns_the_corpse_handle_of_the_mapped_creature(self):
        body = function_body(FACTS_GLUE, r"bool StepUnitSpawn\(ai::PlanStep const& step, fx::BossSpawnObs& out\) override")
        self.assertIn("_c.map->GetId() != plan->map", body)
        self.assertIn("LootSpawnOfStep(_c, step)", body)
        self.assertIn("out = ObserveSpawn(_c, spawnId, true);", body)


if __name__ == "__main__":
    unittest.main()
