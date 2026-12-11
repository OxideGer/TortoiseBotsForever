// Standalone regression test for the warlock curse slot
// (runtime/policy/class/WarlockCurseSlotPolicy.h):
//   - a player's order for one curse replaces whatever curse the caster has on
//     the target, in both directions (Elements to Weakness and back), while an
//     automatic pick never replaces;
//   - the debuff cap lets an ordered cast through only when it replaces the
//     caster's own curse (the core swaps the aura, so the count stays flat),
//     and keeps blocking a cast that would add a debuff.
//
// Build and run:
//   g++ -std=c++17 -Wall -Wextra tools/test_warlock_curse_slot_policy.cpp -o /tmp/test_warlock_curse_slot
//   /tmp/test_warlock_curse_slot

#include "../runtime/policy/class/WarlockCurseSlotPolicy.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

using namespace TortoiseBots;

static int checks = 0;
#define CHECK(cond) do { \
    ++checks; \
    if (!(cond)) { \
        std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        std::exit(1); \
    } \
} while (0)

// Each curse has its panel row; Elements also answers to the merged Shadow
// alias. A curse with no row (or an unknown name) maps to nothing.
static void TestManualRows()
{
    CHECK(WarlockCurseManualStrategies("curse of the elements") ==
          (std::vector<std::string>{ "curse elements", "curse shadow" }));
    CHECK(WarlockCurseManualStrategies("curse of agony") == (std::vector<std::string>{ "curse agony" }));
    CHECK(WarlockCurseManualStrategies("curse of doom") == (std::vector<std::string>{ "curse doom" }));
    CHECK(WarlockCurseManualStrategies("curse of recklessness") ==
          (std::vector<std::string>{ "curse recklessness" }));
    CHECK(WarlockCurseManualStrategies("curse of weakness") == (std::vector<std::string>{ "curse weakness" }));
    CHECK(WarlockCurseManualStrategies("curse of tongues") == (std::vector<std::string>{ "curse tongues" }));
    CHECK(WarlockCurseManualStrategies("curse of exhaustion") ==
          (std::vector<std::string>{ "curse exhaustion" }));
    CHECK(WarlockCurseManualStrategies("corruption").empty());
    CHECK(WarlockCurseManualStrategies("").empty());
}

// An ordered cast replaces the running curse whichever direction the order
// moves; an automatic pick for another curse is not an order.
static void TestOrderSelectsOnlyItsOwnCast()
{
    CHECK(WarlockCurseIsPlayerOrdered("curse of the elements", "curse of the elements", false));
    CHECK(WarlockCurseIsPlayerOrdered("curse of weakness", "curse of weakness", false));
    // Switching away from Elements: the Weakness order selects Weakness, and
    // the automatic Elements pick it left behind does not select Elements.
    CHECK(WarlockCurseIsPlayerOrdered("curse of weakness", "curse of the elements", false) == false);
    // And back again.
    CHECK(WarlockCurseIsPlayerOrdered("curse of the elements", "curse of weakness", false) == false);
    // No order: nothing is player-ordered.
    CHECK(WarlockCurseIsPlayerOrdered("", "curse of weakness", false) == false);
    // A manual row is a player order even beside another saved order.
    CHECK(WarlockCurseIsPlayerOrdered("curse of the elements", "curse of weakness", true));
    CHECK(WarlockCurseIsPlayerOrdered("", "curse of the elements", true));
    CHECK(WarlockCurseIsPlayerOrdered("", "", true) == false);
}

// The core keeps one Curse and one Bane slot per warlock: Agony and Doom are
// Banes, every other curse lands in the Curse slot, and a cast only swaps the
// caster's aura in its own slot.
static void TestSlots()
{
    for (std::string const bane : { "curse of agony", "curse of doom" })
        CHECK(WarlockCurseIsBane(bane));
    for (std::string const curse : { "curse of the elements", "curse of weakness", "curse of tongues",
                                     "curse of recklessness", "curse of exhaustion" })
        CHECK(WarlockCurseIsBane(curse) == false);
}

// The debuff cap: an order that replaces this caster's own curse in the same
// slot keeps the count flat; an order into the other slot (or an automatic
// pick) would add a debuff and stays capped.
static void TestCapAllowsOnlyInPlaceReplacement()
{
    CHECK(WarlockCurseReplacesAtCap(true, true));
    CHECK(WarlockCurseReplacesAtCap(true, false) == false);
    CHECK(WarlockCurseReplacesAtCap(false, true) == false);
    CHECK(WarlockCurseReplacesAtCap(false, false) == false);
}

int main()
{
    TestManualRows();
    TestOrderSelectsOnlyItsOwnCast();
    TestSlots();
    TestCapAllowsOnlyInPlaceReplacement();
    std::printf("All %d warlock curse slot checks PASSED!\n", checks);
    return 0;
}
