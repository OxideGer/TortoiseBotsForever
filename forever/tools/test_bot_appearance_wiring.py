#!/usr/bin/env python3
"""Wiring pins for the new bot's appearance (TBF #594).

No build, no network, no core. The decision is the pure picker
(`forever/src/host/TbBotAppearancePure.h`) and its test
(`tools/test_bot_appearance_policy.cpp`, compiled and run by
`tools/verify_all.sh`). This file pins the call chain so every new bot of a
race and gender can no longer be created with the same default look:

  1 the shared creation path (pool, hire and auction-house seller) rolls the
     appearance and puts it in the create info before `Player::Create`
  2 the roll reads ForeverCore's own customisation tables, checks the set with
     the core's appearance check and drops it on refusal (the default look)
  3 only a validated explicit creator edit can change the look after creation
  4 the picker test exists and builds the header the module uses

Run:
  python3 -m unittest forever/tools/test_bot_appearance_wiring.py
  python3 forever/tools/run_tools_tests.py test_bot_appearance
"""
import pathlib
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
MGR = ROOT / "forever/src/TbBotMgr.cpp"
PURE = ROOT / "forever/src/host/TbBotAppearancePure.h"
PURE_TEST = ROOT / "tools/test_bot_appearance_policy.cpp"
POOL = ROOT / "forever/src/host/pool/TbPoolCreate.cpp"
HIRE = ROOT / "forever/src/host/hire/TbHireProvision.cpp"
SELLER = ROOT / "forever/src/host/TbHostAhBotSeller.cpp"


def read(path):
    return path.read_text(encoding="utf-8")


def body(text, start, end):
    i = text.index(start)
    return text[i:text.index(end, i + len(start))]


class CreationPath(unittest.TestCase):
    def test_creation_rolls_the_appearance_before_the_core_makes_the_character(self):
        create = body(read(MGR), "std::string BotMgr::CreateCharacter(", "bool BotMgr::CreationInFlight(")
        roll = create.index("if (!RollAppearance(*pending->session, race, playerClass, gender, info, look))")
        self.assertIn('return "invalid appearance";', create[roll:create.index("player->Create(")])
        self.assertLess(roll, create.index("player->Create("))
        self.assertLess(create.index("info.UseNPE = false;"), roll)

    def test_one_creation_path_for_pool_hire_and_seller(self):
        self.assertIn("BotMgr::Instance().CreateCharacter(", read(POOL))
        self.assertIn("BotMgr::Instance().CreateCharacter(", read(HIRE))
        self.assertIn("BotMgr::Instance().CreateCharacter(", read(SELLER))


class Roll(unittest.TestCase):
    def test_roll_reads_the_cores_customisation_data(self):
        options = body(read(MGR), "hire::LookOptions hire::AppearanceOptions(", "bool RollAppearance(")
        self.assertIn("sDB2Manager.GetCustomiztionOptions(race, gender)", options)
        self.assertIn("sDB2Manager.GetCustomiztionChoices(option->ID)", options)
        roll = body(read(MGR), "bool RollAppearance(", "} // namespace")
        self.assertIn("hire::AppearanceOptions(session, race, playerClass, gender)", roll)
        self.assertIn("hire::ApplyLook(picked, look, groups)", roll)
        self.assertIn("appearance::PickOnePerGroup(", roll)

    def test_roll_checks_the_set_with_the_core_and_falls_back_to_the_default(self):
        roll = body(read(MGR), "bool RollAppearance(", "} // namespace")
        self.assertLess(roll.index("info.Customizations.emplace_back()"),
                        roll.index("session.NormalizeDependentChoices("))
        self.assertLess(roll.index("session.NormalizeDependentChoices("),
                        roll.index("session.ValidateAppearance("))
        self.assertLess(roll.index("session.ValidateAppearance("),
                        roll.index("info.Customizations.clear();"))


class StableLook(unittest.TestCase):
    def test_only_creation_and_authorized_creator_edit_write_the_look(self):
        hits = []
        for path in (ROOT / "forever/src").rglob("*.cpp"):
            text = read(path)
            if "Customizations" in text or "PickOnePerGroup" in text:
                hits.append(path)
        provision = ROOT / "forever/src/host/hire/TbHireProvision.cpp"
        self.assertCountEqual(hits, [MGR, provision])
        source = read(provision)
        edit = body(source, "static void HandleCreatorEdit(", 'addon::Ack(player, "creatoredit"')
        self.assertEqual(source.count("->SetCustomizations("), 1)
        write = edit.index("bot->SetCustomizations(")
        self.assertLess(edit.index("!EditableHire(player, bot)"), write)
        self.assertLess(edit.index("!bot->GetSession()->ValidateAppearance("), write)
        self.assertLess(write, edit.index("bot->SaveToDB()"))

    def test_relog_and_reseed_do_not_reroll(self):
        mgr = read(MGR)
        self.assertEqual(mgr.count("appearance::PickOnePerGroup("), 1)
        self.assertEqual(mgr.count("RollAppearance("), 3)  # definition, preview and creation
        preview = body(mgr, "hire::Look hire::ResolveCreatorLook(", "std::string BotMgr::CreateCharacter(")
        self.assertIn("RollAppearance(session, race, classId, gender, info, look, existing)", preview)
        self.assertNotIn("SetCustomizations(", preview)
        self.assertNotIn("SaveToDB(", preview)


class PickerTest(unittest.TestCase):
    def test_picker_test_builds_the_header_the_module_uses(self):
        self.assertIn("TbBotAppearancePure.h", read(PURE_TEST))
        self.assertIn("#include \"host/TbBotAppearancePure.h\"", read(MGR))
        self.assertIn("PickOnePerGroup", read(PURE))
        self.assertIn("IsCompleteChoiceSet", read(PURE))


if __name__ == "__main__":
    unittest.main()
