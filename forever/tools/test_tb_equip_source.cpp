// Standalone test of the `.tb equip <item id>` copy choice (forever/src/host/cmd/TbTestTargetPure.h, issue #788):
//   g++ -std=c++17 -O1 -Wall -Wextra -I forever/src forever/tools/test_tb_equip_source.cpp -o /tmp/test_tb_equip_source && /tmp/test_tb_equip_source
// The command must wear a copy the character already owns: a worn copy is left alone, a bag copy is worn, and only a character that owns
// neither gets a new instance. The bag rule is `.tb removeitem`'s (target::IsBagStack).
#include "host/cmd/TbTestTargetPure.h"

#include <cstdint>
#include <cstdio>
#include <initializer_list>
#include <vector>

namespace tg = TortoiseBots::h3::target;

static int g_checks = 0, g_fail = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_fail; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

namespace
{
constexpr std::uint8_t kBackpack = tg::kBagZero;
constexpr std::uint8_t kWornBag = tg::kBagStart;
constexpr std::uint8_t kReagentBag = tg::kReagentBagEnd - 1;
constexpr std::uint8_t kBackpackSlots = 16;
constexpr std::uint32_t kSword = 100, kShield = 200;

std::vector<tg::HeldItem> Held(std::initializer_list<tg::HeldItem> items)
{
    return std::vector<tg::HeldItem>(items);
}
}

int main()
{
    // The first bag copy of the entry wins: backpack, then a worn bag, then the reagent bag; another entry or a traded stack is skipped.
    {
        auto const held = Held({
            { kShield, kBackpack, tg::kBackpackStart, false },
            { kSword, kBackpack, tg::kBackpackStart + 1, false },
            { kSword, kWornBag, 2, false },
            { kSword, kReagentBag, 0, false },
        });
        CHECK(tg::FindBagCopy(held, kSword, kBackpackSlots) == 1);
        CHECK(tg::FindBagCopy(held, kShield, kBackpackSlots) == 0);
    }
    // An equipped piece is not a bag copy, however many copies the character holds.
    {
        auto const held = Held({ { kSword, kBackpack, 3, false } });
        CHECK(tg::FindBagCopy(held, kSword + 1, kBackpackSlots) == -1);
        CHECK(tg::FindBagCopy(Held({ { kSword, tg::kBagZero, 0, false } }), kSword, kBackpackSlots) == -1);
    }
    // The backpack range is `backpackSlots` long; the slots past it (bank, keyring, child equipment) are not bags.
    {
        CHECK(tg::FindBagCopy(Held({ { kSword, kBackpack, tg::kBackpackStart + kBackpackSlots - 1, false } }), kSword, kBackpackSlots) == 0);
        CHECK(tg::FindBagCopy(Held({ { kSword, kBackpack, tg::kBackpackStart + kBackpackSlots, false } }), kSword, kBackpackSlots) == -1);
    }
    // An open trade is not a copy the command may wear: the trade guard refuses the command before anything moves.
    {
        CHECK(tg::FindBagCopy(Held({ { kSword, kBackpack, tg::kBackpackStart, true } }), kSword, kBackpackSlots) == -1);
    }
    // A worn bag's contents and the reagent bag are bags; the worn bag item itself is a bag slot, not gear.
    {
        CHECK(tg::FindBagCopy(Held({ { kSword, kWornBag, 0, false } }), kSword, kBackpackSlots) == 0);
        CHECK(tg::FindBagCopy(Held({ { kSword, kReagentBag, 7, false } }), kSword, kBackpackSlots) == 0);
    }

    // The choice: what is worn wins (a repeated additem+equip never makes a second copy), then a bag copy, then only then a new item.
    {
        CHECK(tg::ChooseEquipSource(true, -1, false) == tg::EquipSource::AlreadyWorn);
        CHECK(tg::ChooseEquipSource(true, 0, false) == tg::EquipSource::AlreadyWorn);
        CHECK(tg::ChooseEquipSource(false, 0, false) == tg::EquipSource::BagCopy);
        CHECK(tg::ChooseEquipSource(false, 3, false) == tg::EquipSource::BagCopy);
        CHECK(tg::ChooseEquipSource(false, -1, false) == tg::EquipSource::CreateNew);
    }
    // A ring or a trinket whose other slot is free takes a second copy: the bag copy when one is owned, else a new one.
    {
        CHECK(tg::ChooseEquipSource(true, 0, true) == tg::EquipSource::BagCopy);
        CHECK(tg::ChooseEquipSource(true, -1, true) == tg::EquipSource::CreateNew);
    }

    if (g_fail)
    {
        std::printf("FAIL: %d of %d checks failed\n", g_fail, g_checks);
        return 1;
    }
    std::printf("PASS: test_tb_equip_source (%d checks, 0 failed)\n", g_checks);
    return 0;
}
