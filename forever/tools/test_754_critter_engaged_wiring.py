"""Wiring pins for the run's engaged read and ambient units.

A critter (or a one-hp creature) is no objective: a party held in combat by one alone must leave the fight instead of
running the fight ceiling to its pause. The pure rules live in TbRunFactsPure.h and `test_run_facts.cpp` proves them
(the direct checks and the `critter` scenario). These pins prove the glue only a server can run: the engaged read asks
MemberInCombat per bot, notes every combat partner before the engaged filters, and hands the critter-only answer to
the pure reader, which drops ambient units from the engaged list and the member lists.

Run: python3 -m unittest forever/tools/test_754_critter_engaged_wiring.py
"""
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
SRC = ROOT / "forever" / "src"


def text(rel):
    return (SRC / rel).read_text()


def block(source, marker, end_marker):
    start = source.index(marker)
    end = source.index(end_marker, start)
    return source[start:end]


class CritterEngagedRead(unittest.TestCase):
    def test_the_pure_rule_drops_ambient_units(self):
        pure = text("host/run/TbRunFactsPure.h")
        ambient = block(pure, "inline bool AmbientUnit(", "// One bot's combat partners as the glue read them")
        self.assertIn("kCreatureCritter", ambient)
        self.assertIn("e.maxHealth == 1", ambient)
        self.assertIn("e.creature", ambient)
        read = block(pure, "inline void ReadFightFacts(", "// ---- objects, waits, tasks")
        self.assertIn("if (AmbientUnit(e))", read)
        self.assertIn("!AmbientUnit(e) && plan->KillFirstRank(e.entry) >= 0", read)

    def test_the_pure_rule_ends_a_critter_only_fight(self):
        pure = text("host/run/TbRunFactsPure.h")
        decision = block(pure, "inline bool CritterOnlyCombat(", "// The fight reads of one tick")
        self.assertIn("if (!b.inCombat)", decision)
        self.assertIn("if (!b.read || !b.allAmbient)", decision)
        read = block(pure, "inline void ReadFightFacts(", "// ---- objects, waits, tasks")
        cleared = block(read, "if (critterOnlyCombat && full)", "if (plan && !plan->killFirst.empty())")
        self.assertIn("f.anyInCombat = false;", cleared)
        self.assertIn("f.leadInCombat = false;", cleared)
        self.assertIn("f.staleCombat = false;", cleared)
        self.assertIn("m.inCombat = false;", cleared)

    def test_the_glue_notes_every_partner_before_the_engaged_filters(self):
        facts = text("host/run/TbRunFacts.cpp")
        engaged = block(facts, "void ReadEngaged(Ctx& c, Facts& f)", "// ---- the guard reads")
        self.assertIn("std::vector<fx::CombatPartners> partners;", engaged)
        self.assertIn("bool const botInCombat = bot->IsInCombat();", engaged)
        self.assertIn("bool const petInCombat = pet && pet->IsAlive() && pet->IsInWorld() && pet->IsInCombat();", engaged)
        self.assertIn("read.read = (!botInCombat || botSaw) && (!petInCombat || petSaw);", engaged)
        self.assertIn("read.allAmbient = !botReal && !petReal;", engaged)
        self.assertIn("if (!IsAmbientCritter(unit))", engaged)
        self.assertIn("auto visitPartner = [&](Unit* unit, bool petSide) -> bool", engaged)
        # Every candidate of the read is noted: the attacker sets and victims through visitPartner, the PvE combat
        # references through note() before the suppression filter (a suppressed reference still names a partner).
        self.assertIn("visitPartner(attacker, false)", engaged)
        self.assertIn("visitPartner(bot->GetVictim(), false)", engaged)
        self.assertIn("note(other, false);", engaged)
        self.assertIn("if (ref.second && ref.second->IsSuppressedFor(bot))", engaged)
        self.assertIn("visitPartner(pet->GetVictim(), true)", engaged)

    def test_the_glue_hands_the_critter_only_answer_to_the_read(self):
        facts = text("host/run/TbRunFacts.cpp")
        engaged = block(facts, "void ReadEngaged(Ctx& c, Facts& f)", "// ---- the guard reads")
        self.assertIn("bool const critterOnly = complete && fx::CritterOnlyCombat(partners);", engaged)
        self.assertIn("fx::ReadFightFacts(f, plan, obs, ownFightRead ? &ownFight : nullptr, &cut, complete, critterOnly);", engaged)

    def test_the_glue_filters_ambient_units_from_the_member_lists(self):
        facts = text("host/run/TbRunFacts.cpp")
        engaged = block(facts, "void ReadEngaged(Ctx& c, Facts& f)", "// ---- the guard reads")
        self.assertIn("if (!fx::AmbientUnit(e) && m.engaged.size() < fx::kMaxListed)", engaged)

    def test_the_ambient_predicate_reads_the_core_types(self):
        facts = text("host/run/TbRunFacts.cpp")
        helper = block(facts, "bool IsAmbientCritter(Unit const* unit)", "// A player the engine runs")
        self.assertIn("unit->IsCreature()", helper)
        self.assertIn("unit->GetCreatureType() == CREATURE_TYPE_CRITTER", helper)
        self.assertIn("unit->GetMaxHealth() == 1", helper)


class CritterScenario(unittest.TestCase):
    def test_the_scenario_holds_combat_with_a_rat_beside_a_finished_pull(self):
        test = (ROOT / "forever" / "tools" / "test_run_facts.cpp").read_text()
        prepare = block(test, "if (scn == \"critter\" && step->kind == ai::PlanStepKind::Pull", "    }\n\n    // ---- StepWorld ----")
        self.assertIn("rat.entry = 2110;", prepare)
        self.assertIn("rat.critter = true;", prepare)
        tick = block(test, "if (w.fightTicks > 0 && --w.fightTicks == 0)", "if (verb == \"rest\"")
        self.assertIn("if (!m.critter && w.step", tick)
        self.assertIn("w.fightTicks = 1;", tick)
        self.assertIn("\"happy\", \"rest\", \"death\", \"wipe\", \"pack\", \"hop\", \"critter\"", test)
        checks = block(test, "// A critter (or a one-hp ambient creature) is never an engaged unit", "}   // namespace")
        self.assertIn("fx::CritterOnlyCombat(partners)", test)
        self.assertIn("fx::ReadFightFacts(f, nullptr, { rat }, nullptr, &cut, true, true);", checks)
        self.assertIn("!f.anyInCombat && !f.leadInCombat", checks)


if __name__ == "__main__":
    unittest.main()
