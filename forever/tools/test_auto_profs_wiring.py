#!/usr/bin/env python3
"""Wiring test for autonomous level-5 profession grants (TbAutoProfs).
Run:
  python3 -m unittest forever/tools/test_auto_profs_wiring.py
  python3 forever/tools/test_auto_profs_wiring.py --mutate   # must FAIL (exit non-zero)
"""
import os
import sys
import unittest

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
MUTATE = False


def read(rel):
    with open(os.path.join(ROOT, rel), "r", encoding="utf-8") as f:
        return f.read()


class TestAutoProfsWiring(unittest.TestCase):
    def test_scripts_hook_login_level_and_config(self):
        scripts = read("forever/src/TbScripts.cpp")
        if MUTATE:
            scripts = scripts.replace("TortoiseBots::autoprofs::Sync", "DisabledAutoProfsSync")
        self.assertIn('#include "host/TbAutoProfs.h"', scripts)
        self.assertIn("TortoiseBots::autoprofs::LoadConfig();", scripts)
        self.assertIn('TortoiseBots::autoprofs::Sync(player, "login");', scripts)
        self.assertIn('TortoiseBots::autoprofs::Sync(player, "level");', scripts)

    def test_host_checks_pool_bot_and_uses_learn_spell(self):
        host = read("forever/src/host/TbAutoProfs.cpp")
        self.assertIn("IsPoolBot", host)
        self.assertIn("LearnSpell", host)
        self.assertIn('"TortoiseBots.AutoProfessions"', host)
        self.assertIn("PlanSkillGrowth", host)
        self.assertIn("RankSpellsForSkill", host)
        self.assertIn("SetSkill(", host)
        self.assertIn("TrainerRecipesBySkill", host)
        self.assertIn("CanAutoLearnRecipe", host)
        self.assertIn("IsClassicSkillLineTier", host)

    def test_trainer_rows_keep_a_pool_bot_to_its_pair(self):
        # The shared trainer check (trip, probe, visit) asks the pair rule before anything else.
        town = read("forever/src/host/TbHostTown.cpp")
        fn = town[town.index("bool CanTeachTrainerSpellFor("):]
        fn = fn[:fn.index("\n}\n")]
        guard = fn.index("TortoiseBots::autoprofs::TrainerRowFitsPlan(bot, spell.spellId)")
        self.assertLess(guard, fn.index("ai::TrainerRankDueAndAffordable("))
        self.assertIn('"not-profession-pair"', fn)
        host = read("forever/src/host/TbAutoProfs.cpp")
        rule = host[host.index("bool TrainerRowFitsPlan(Player const* bot, uint32_t trainerSpellId)"):]
        rule = rule[:rule.index("\n}\n")]
        self.assertIn("BotMgr::Instance().IsPoolBot(bot->GetGUID())", rule)
        self.assertIn("TrainerPrimaryFitsPlan(true,", rule)
        self.assertIn("NewPrimarySkillTaughtBy(trainerSpellId)", rule)
        taught = host[host.index("uint32_t NewPrimarySkillTaughtBy(uint32_t trainerSpellId)"):]
        taught = taught[:taught.index("\n}\n")]
        # Read as the core's Trainer::CanTeachSpell reads it: the row, then each spell it teaches.
        self.assertIn("IsPrimaryProfessionFirstRank()", taught)
        self.assertIn("SPELL_EFFECT_LEARN_SPELL", taught)
        self.assertIn("SPELL_EFFECT_SKILL", taught)

    def test_explicit_trainer_orders_outrank_the_pair_rule(self):
        # A commanded visit keeps the trainer's full offer; only the automation is restricted.
        town = read("forever/src/host/TbHostTown.cpp")
        fn = town[town.index("bool CanTeachTrainerSpellFor("):]
        fn = fn[:fn.index("\n}\n")]
        self.assertIn("bool enforceProfessionPair", fn)
        self.assertIn("if (enforceProfessionPair && !TortoiseBots::autoprofs::TrainerRowFitsPlan(", fn)
        prof = read("forever/src/host/TbHostProfession.cpp")
        learn = prof[prof.index("bool LearnProfession("):]
        learn = learn[:learn.index("\n}\n")]
        self.assertIn(
            "CanTeachTrainerSpell(bot, trainer, sp, discountMod, &refusal, /*enforceProfessionPair=*/false)", learn)
        action = read("ai/playerbot/strategy/actions/TrainerAction.cpp")
        self.assertIn("visitEnforceProfessionPair = event.GetOwner() == nullptr;", action)
        self.assertIn("CanTeachTrainerSpell(bot, creature, *tSpell, visitEnforceProfessionPair)", action)

    def test_trainer_trips_use_the_pair_rule(self):
        # The trip need and the destination chooser share this row list, so it must ask the same rule.
        travel = read("forever/src/host/TbHostTravelPurposes.cpp")
        fits = travel[travel.index("bool TradeRowFitsBot("):]
        fits = fits[:fits.index("\n}\n")]
        self.assertIn("TortoiseBots::autoprofs::TrainerRowFitsPlan(bot, row.spellId)", fits)
        key = travel[travel.index("TrainerStateKey GenericStateKey("):]
        key = key[:key.index("\n}\n")]
        self.assertIn("TortoiseBots::autoprofs::Enabled()", key)
        self.assertIn("TortoiseBots::BotMgr::Instance().IsPoolBot(bot->GetGUID())", key)

    def test_conf_dist_default_on(self):
        conf = read("forever/conf/tortoisebots.conf.dist")
        self.assertIn("TortoiseBots.AutoProfessions = 1", conf)


if __name__ == "__main__":
    if "--mutate" in sys.argv:
        MUTATE = True
        sys.argv.remove("--mutate")
    unittest.main()
