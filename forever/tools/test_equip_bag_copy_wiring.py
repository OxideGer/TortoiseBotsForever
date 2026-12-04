"""Wiring pins for `.tb equip <item id>` wearing the copy the character already owns (issue #788).

`.tb additem` creates the item (and may already wear it) and then `.tb equip <item id>` used to create a SECOND instance: the id form
always went through `CanEquipNewItem`/`StoreNewItemInBestSlots`/`SwapItem`, so the added copy it displaced landed in the bags and every
hand-geared bot ended with 12-13 extra copies, refusing `.tb run start` with `bags`. The id form now leaves a worn copy alone, wears a bag
copy from its bag slot, and creates an instance only when the character owns neither.

Run:
  python3 -m unittest forever/tools/test_equip_bag_copy_wiring.py
  python3 forever/tools/test_equip_bag_copy_wiring.py --mutate   # must FAIL (exit non-zero)
"""
import pathlib
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
KIT = (ROOT / "forever" / "src" / "host" / "TbTestKit.cpp").read_text()
PURE = (ROOT / "forever" / "src" / "host" / "cmd" / "TbTestTargetPure.h").read_text()
DOCS = (ROOT / "forever" / "docs" / "TB-COMMANDS.md").read_text()
MANUAL = (ROOT / "docs" / "play" / "commands" / "README.md").read_text()

WEAR_BAG = "Item* fresh = source == target::EquipSource::BagCopy ? bagged : nullptr;"


def handler(text):
    i = text.index("bool HandleEquip(")
    return text[i:text.index("\n}\n", i)]


def check(kit=KIT, pure=PURE, docs=DOCS, manual=MANUAL):
    fn = handler(kit)
    # The three-way choice is made before anything is created: the worn copy is read, the bag copy is chosen, and the choice is asked.
    for needle in (
        "WornCopy(bot, item)",
        "BagCopy(bot, item)",
        "target::ChooseEquipSource(wornCopy != nullptr, bagged ? 0 : -1, secondSlotFree)",
        "source == target::EquipSource::AlreadyWorn",
        WEAR_BAG,
    ):
        if needle not in fn:
            raise AssertionError(".tb equip is missing the owned-copy choice: %s" % needle)
    # The free second slot is the core's own answer for the item's pair: only a ring or a trinket asks, with swap = false, and it probes
    # the copy the command would wear (the bag copy when one exists) so the ownership limit counts it correctly.
    for needle in (
        "proto->GetInventoryType() == INVTYPE_FINGER || proto->GetInventoryType() == INVTYPE_TRINKET",
        "InventoryResult const probe = bagged ? bot->CanEquipItem(NULL_SLOT, dest, bagged, false)",
        "secondSlotFree = probe == EQUIP_ERR_OK;",
    ):
        if needle not in fn:
            raise AssertionError(".tb equip does not ask whether the pair still has a free slot: %s" % needle)
    # A worn bag is not an Equipment item, so the worn lookup also walks the equipped bag and reagent bag slots.
    if "bot->GetItemByEntry(entry, ItemSearchLocation::Equipment)" not in kit:
        raise AssertionError("the worn lookup must read the equipment and profession slots")
    if "for (uint8 slot = INVENTORY_SLOT_BAG_START; slot < REAGENT_BAG_SLOT_END; ++slot)" not in kit:
        raise AssertionError("the worn lookup must read the equipped bag and reagent bag slots")
    # The create half runs only when the character owns neither copy, and it is the only place that stores a new instance.
    create = fn[fn.index("if (!fresh)"):]
    if "checkEquip(nullptr, dest)" not in create:
        raise AssertionError(".tb equip lost the core's new-item check")
    if "bot->StoreNewItemInBestSlots(item, 1, ItemContext::NONE)" not in create:
        raise AssertionError(".tb equip lost the store of a new instance")
    # Both the created and the bag copy end in the same core swap: the instance moves, the displaced piece goes to the bags.
    after_choice = fn[fn.index(WEAR_BAG):]
    if "bot->SwapItem(fresh->GetPos(), swapDest)" not in after_choice:
        raise AssertionError(".tb equip must wear the chosen copy with Player::SwapItem")
    # An off hand the two-hander retry released before the swap is still a host move: it must reach the item-push memo and the `replace` rule.
    if "ObjectGuid const offhandBeforeGuid" not in fn or "tbhost::loot::NoteBagItem(bot, offhandBeforeGuid);" not in fn:
        raise AssertionError("the off hand the two-hander retry releases must still reach the item-push memo")
    if fn.index("ObjectGuid const offhandBeforeGuid") > fn.index("checkEquip(nullptr, dest)"):
        raise AssertionError(".tb equip captures the off-hand GUID after the retry could move it")

    # The pure half: a bag copy is a bag stack of the entry (never equipped, banked, keyring, child equipment or traded), and a worn copy wins
    # unless the pair still has a free slot.
    if "inline int FindBagCopy(" not in pure or "enum class EquipSource" not in pure:
        raise AssertionError("TbTestTargetPure.h lacks the bag-copy choice")
    if "if (alreadyWorn && !secondSlotFree)" not in pure or "EquipSource::AlreadyWorn" not in pure:
        raise AssertionError("the choice must leave a worn copy alone when the pair is full")
    if "return bagCopyIndex >= 0 ? EquipSource::BagCopy : EquipSource::CreateNew;" not in pure:
        raise AssertionError("the choice must wear a bag copy and create only when there is none")

    line = next((l for l in docs.splitlines() if l.startswith("* `.tb equip [<character>] <item id> [replace]`")), "")
    if not line:
        raise AssertionError("TB-COMMANDS.md has no `.tb equip <item id>` contract line")
    body = docs[docs.index(line):docs.index(line) + 4000]
    for needle in ("already owns", "worn copy", "bag copy", "only when the character owns none", "ring or trinket"):
        if needle not in body:
            raise AssertionError("TB-COMMANDS.md `.tb equip` line must say %s" % needle)
    if "no second copy" not in manual:
        raise AssertionError("the command manual must promise that additem+equip leaves no second copy")
    if "ring or trinket already on" not in manual:
        raise AssertionError("the command manual must say that a worn ring or trinket still takes a second copy")


class EquipBagCopyWiring(unittest.TestCase):
    def test_wiring(self):
        check()

    def test_mutations_are_caught(self):
        with self.assertRaises(AssertionError):
            check(kit=KIT.replace(WEAR_BAG, "Item* fresh = nullptr;"))
        with self.assertRaises(AssertionError):
            check(kit=KIT.replace("Item* const wornCopy = WornCopy(bot, item);", "Item* const wornCopy = nullptr;"))
        with self.assertRaises(AssertionError):
            check(kit=KIT.replace("target::ChooseEquipSource(wornCopy != nullptr, bagged ? 0 : -1, secondSlotFree)",
                                  "target::ChooseEquipSource(false, bagged ? 0 : -1, secondSlotFree)"))
        with self.assertRaises(AssertionError):
            check(kit=KIT.replace("secondSlotFree = probe == EQUIP_ERR_OK;", "secondSlotFree = false;"))
        with self.assertRaises(AssertionError):
            check(kit=KIT.replace("InventoryResult const probe = bagged ? bot->CanEquipItem(NULL_SLOT, dest, bagged, false)",
                                  "InventoryResult const probe = bagged ? bot->CanEquipNewItem(NULL_SLOT, dest, item, false)"))
        with self.assertRaises(AssertionError):
            check(pure=PURE.replace("if (alreadyWorn && !secondSlotFree)", "if (false)"))
        with self.assertRaises(AssertionError):
            check(pure=PURE.replace("if (alreadyWorn && !secondSlotFree)", "if (alreadyWorn)"))
        with self.assertRaises(AssertionError):
            check(docs=DOCS.replace("only when the character owns none", "always"))

    def test_the_pure_choice_cpp(self):
        cxx = shutil.which("g++")
        if not cxx:
            self.skipTest("no g++ on PATH")
        with tempfile.TemporaryDirectory() as tmp:
            exe = pathlib.Path(tmp) / "test_tb_equip_source"
            built = subprocess.run(
                [cxx, "-std=c++17", "-O1", "-Wall", "-Wextra", "-I", str(ROOT / "forever" / "src"),
                 str(ROOT / "forever" / "tools" / "test_tb_equip_source.cpp"), "-o", str(exe)],
                capture_output=True, text=True,
            )
            self.assertEqual(built.returncode, 0, built.stderr)
            ran = subprocess.run([str(exe)], capture_output=True, text=True)
            self.assertEqual(ran.returncode, 0, ran.stdout + ran.stderr)


if __name__ == "__main__":
    if "--mutate" in sys.argv:
        try:
            check(kit=KIT.replace(WEAR_BAG, "Item* fresh = nullptr;"))
        except AssertionError as e:
            print("mutation caught:", e)
            sys.exit(1)
        sys.exit(0)
    unittest.main()
