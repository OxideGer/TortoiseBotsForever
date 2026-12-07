#!/usr/bin/env python3
"""Wiring pin for `.tb equip` on a character that already wears the slot (issue #482).

The hand-equip path asked the core for a FREE slot: `Player::CanEquipNewItem(NULL_SLOT, dest, id, swap = false)`. For a
single-slot item type whose slot is worn (chest, feet, legs, ...) the core's `FindEquipSlot` returns NULL_SLOT, and
`CanEquipItem` answers `EQUIP_ERR_NOT_EQUIPPABLE` before it ever reaches its `EQUIP_ERR_NO_SLOT_AVAILABLE` branch. So every
piece a geared bot already had in that slot read as unwearable and `.tb equip` refused it, while `.tb gear set` equipped the
same item through the same core calls with `swap = true`.

The command now asks the question its siblings ask: `CanEquipNewItem(..., swap = true)`, the check `.tb itemscan` makes. A
free slot is equipped directly; a taken one is swapped (the item into the bags, the core's `Player::SwapItem` puts it on and
the worn piece into the bags); a two-hander whose off hand cannot be stored moves the off hand out (bags, then mailbox, never
destroyed) and asks again. That retry is shared by the created instance and the bag copy: with full bags the bag copy's `CanEquipItem(swap = true)` answers
`EQUIP_ERR_CANT_SWAP` for the worn off hand's missing room just the same. `replace` no longer decides whether a swap happens;
it decides whether a disposable displaced piece is destroyed.

Run:
  python3 -m unittest forever/tools/test_equip_taken_slot_wiring.py
  python3 forever/tools/test_equip_taken_slot_wiring.py --mutate   # must FAIL (exit non-zero)
"""
import pathlib
import sys
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
KIT = (ROOT / "forever" / "src" / "host" / "TbTestKit.cpp").read_text()
DOC = (ROOT / "forever" / "docs" / "TB-COMMANDS.md").read_text()

CHECK_LAMBDA = "auto const checkEquip = [&](Item* piece, uint16& dest)"
NEW_CHECK = "bot->CanEquipNewItem(NULL_SLOT, dest, item, true)"
ITEM_CHECK = "bot->CanEquipItem(NULL_SLOT, dest, piece, true)"
CREATE_CALL = "InventoryResult result = checkEquip(nullptr, dest);"
BAG_CALL = "InventoryResult result = checkEquip(fresh, swapDest);"
DIRECT_BAG_CHECK = "bot->CanEquipItem(NULL_SLOT, swapDest, fresh, true)"
FREE_CHECK = "CanEquipNewItem(NULL_SLOT, dest, item, false)"
DESTROY_GATE = "bool const mayDestroy = replace && replace::MayDestroyReplacedItem("


def handler(text):
    i = text.index("bool HandleEquip(")
    return text[i:text.index("\n}\n", i)]


def code(text):
    """The handler without its `//` comments: the comment names the answers the code no longer branches on."""
    return "\n".join(line.split("//", 1)[0].rstrip() for line in text.splitlines())


def check(equip_src):
    fn = code(handler(equip_src))
    at = fn.find(CHECK_LAMBDA)
    if at < 0:
        raise AssertionError(".tb equip has no shared equip check")
    lam = fn[at:fn.find("\n    };", at)]
    new_at = lam.find(NEW_CHECK)
    item_at = lam.find(ITEM_CHECK)
    retry_at = lam.find("result != EQUIP_ERR_CANT_SWAP")
    release_at = lam.find("KeepReplacedItem(bot, off)")
    if min(new_at, item_at, retry_at, release_at) < 0:
        raise AssertionError(".tb equip does not check, then release the off hand and retry")
    if not (new_at < retry_at and item_at < retry_at and retry_at < release_at):
        raise AssertionError(".tb equip has no two-hander off-hand release before the retried check")
    if lam.find(NEW_CHECK, release_at) < 0 or lam.find(ITEM_CHECK, release_at) < 0:
        raise AssertionError(".tb equip does not retry both the new-item and the bag-copy check after moving the off hand")
    # The command keeps what it moves: only `replace`, after the swap, may destroy a displaced piece.
    if "ReleaseReplacedItem(" in fn:
        raise AssertionError(".tb equip destroys the off hand it moves instead of keeping it (KeepReplacedItem)")
    # The off hand leaves the body only when the core lets it go, and a bag copy preflights the piece the swap displaces first.
    for gate in ("bot->IsAlive()", "bot->CanUnequipItem(offhandPos, false)", "mainhandFits(piece)"):
        gate_at = lam.find(gate)
        if gate_at < 0 or gate_at > release_at:
            raise AssertionError(".tb equip moves the off hand before the gate %s" % gate)
    # The main-hand piece must pass the core's unequip gate and still fit, before anything moves.
    for needle in ("bot->CanUnequipItem(mainhandPos, true)",
                   "bot->CanStoreItem(incoming->GetBagSlot(), incoming->GetSlot(), room, displaced, true)"):
        if needle not in fn:
            raise AssertionError(".tb equip does not preflight the displaced main-hand piece: %s" % needle)
    # A created instance is staged before the off hand moves, so a full backpack cannot strand the off hand in the mailbox.
    special = fn.find("result == EQUIP_ERR_CANT_SWAP && proto->GetInventoryType() == INVTYPE_2HWEAPON && offhandWorn && mainhandTaken")
    if special < 0:
        raise AssertionError(".tb equip has no staged created-instance path for a taken main hand")
    staged = fn.find("bot->StoreNewItemInBestSlots(item, 1, ItemContext::NONE)", special)
    preflight = fn.find("mainhandFits(fresh)", special)
    move = fn.find("KeepReplacedItem(bot, bot->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_OFFHAND))", special)
    off_gate = fn.find("bot->CanUnequipItem(offhandPos, false)", special)
    main_gate = fn.find("bot->CanUnequipItem(mainhandPos, true)", special)
    if not (special < off_gate < staged and special < main_gate < staged < preflight < move):
        raise AssertionError(".tb equip creates, moves or checks out of order on the staged created-instance path")
    # Both paths go through it: the created instance and the bag copy (the regression: the bag copy used to call CanEquipItem directly).
    outside = fn.replace(lam, "")
    for direct in (NEW_CHECK, ITEM_CHECK, DIRECT_BAG_CHECK):
        if direct in outside:
            raise AssertionError(".tb equip checks outside the shared two-hander retry: %s" % direct)
    if CREATE_CALL not in fn or BAG_CALL not in fn:
        raise AssertionError(".tb equip does not run the shared check for both a created instance and a bag copy")
    if fn.count(FREE_CHECK) != 1 or "INVTYPE_FINGER" not in fn:
        raise AssertionError(".tb equip uses a free-slot check outside the ring/trinket pair (NOT_EQUIPPABLE for every worn slot)")
    for answer in ("EQUIP_ERR_NOT_EQUIPPABLE", "EQUIP_ERR_NO_SLOT_AVAILABLE"):
        if answer in fn:
            raise AssertionError(".tb equip still treats %s as the refusal instead of asking with swap = true" % answer)

    free_at = fn.find("Item* worn = bot->EquipNewItem(dest, item, ItemContext::NONE, true);", at)
    if free_at < 0:
        raise AssertionError(".tb equip lost the direct equip of a free slot")
    guard_at = fn.find("GetItemByPos(INVENTORY_SLOT_BAG_0, slot)", at)
    if guard_at < 0 or guard_at > free_at:
        raise AssertionError(".tb equip equips without first proving the slot free")

    store_at = fn.find("bot->StoreNewItemInBestSlots(item, 1, ItemContext::NONE)", free_at)
    swap_at = fn.find("bot->SwapItem(fresh->GetPos(), swapDest);", free_at)
    if store_at < 0 or swap_at < store_at:
        raise AssertionError(".tb equip no longer swaps a taken slot (store then Player::SwapItem)")

    if DESTROY_GATE not in fn:
        raise AssertionError(".tb equip destroys a displaced piece without `replace`")


class EquipTakenSlot(unittest.TestCase):
    def test_the_hand_equip_asks_the_core_with_swap(self):
        check(KIT)

    def test_the_command_doc_describes_the_swap_and_the_replace_destroy(self):
        self.assertIn("`Player::CanEquipNewItem` with swap = true", DOC)
        self.assertIn("With `replace`, a displaced piece is DESTROYED", DOC)

    def test_mutation_free_slot_check_fails(self):
        mutated = KIT.replace(NEW_CHECK, "bot->CanEquipNewItem(NULL_SLOT, dest, item, false)")
        with self.assertRaises(AssertionError):
            check(mutated)

    def test_mutation_bag_copy_skips_the_retry_fails(self):
        mutated = KIT.replace(BAG_CALL, "InventoryResult result = " + DIRECT_BAG_CHECK + ";")
        with self.assertRaises(AssertionError):
            check(mutated)

    def test_mutation_unconditional_destroy_fails(self):
        mutated = KIT.replace(DESTROY_GATE, "bool const mayDestroy = replace::MayDestroyReplacedItem(")
        with self.assertRaises(AssertionError):
            check(mutated)

    def test_mutation_missing_offhand_release_fails(self):
        mutated = KIT.replace("KeepReplacedItem(bot, off)", "ConsumeNothing(bot, off)")
        with self.assertRaises(AssertionError):
            check(mutated)

    def test_mutation_destructive_offhand_move_fails(self):
        mutated = KIT.replace("KeepReplacedItem(bot, off)", "ReleaseReplacedItem(bot, off)")
        with self.assertRaises(AssertionError):
            check(mutated)

    def test_mutation_release_without_unequip_gate_fails(self):
        mutated = KIT.replace("bot->CanUnequipItem(offhandPos, false)", "EQUIP_ERR_OK")
        with self.assertRaises(AssertionError):
            check(mutated)

    def test_mutation_without_mainhand_unequip_gate_fails(self):
        mutated = KIT.replace("bot->CanUnequipItem(mainhandPos, true)", "EQUIP_ERR_OK")
        with self.assertRaises(AssertionError):
            check(mutated)

    def test_mutation_without_staged_create_path_fails(self):
        mutated = KIT.replace("offhandWorn && mainhandTaken", "false")
        with self.assertRaises(AssertionError):
            check(mutated)

    def test_mutation_release_without_displaced_room_preflight_fails(self):
        mutated = KIT.replace(
            "return bot->CanStoreItem(incoming->GetBagSlot(), incoming->GetSlot(), room, displaced, true);",
            "return EQUIP_ERR_OK;")
        with self.assertRaises(AssertionError):
            check(mutated)


if __name__ == "__main__":
    if "--mutate" in sys.argv:
        # The pre-fix shape: the bag copy checks directly, so a full bag refuses it with CANT_SWAP.
        try:
            check(KIT.replace(BAG_CALL, "InventoryResult result = " + DIRECT_BAG_CHECK + ";"))
        except AssertionError as e:
            print("mutation caught:", e)
            sys.exit(1)
        sys.exit(0)
    unittest.main()
