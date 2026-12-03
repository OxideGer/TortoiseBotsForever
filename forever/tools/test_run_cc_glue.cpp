// Standalone check of the run cc glue's class read (forever/src/host/run/TbRunFactsPure.h KnownRunCcForClass): the pure
// half of forever/src/host/run/TbRunFacts.cpp's KnownRunCc. No game types, no server.
//   g++ -std=c++17 -O1 -Wall -Wextra -I. forever/tools/test_run_cc_glue.cpp -o /tmp/test_run_cc_glue && /tmp/test_run_cc_glue
//
// A priest's Shackle Undead, a warlock's Banish and Fear, a rogue's Sap, a druid's Hibernate, a hunter's Freezing Trap and
// Scare Beast, and a paladin's Repentance are each read from the bot's own spell book, and nothing else: a mage's
// Polymorph is MemberFact::polymorph (MemberCc adds it), and a class with no run family carries no bit. A family is given
// only while the bot has learned a rank of it, and one class's spells never become another class's family.
#include "forever/src/host/run/TbRunFactsPure.h"

#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <set>

using namespace TortoiseBots;
namespace fx = TortoiseBots::run::facts;

namespace
{
int checks = 0;

#define CHECK(x) do { \
    if (!(x)) { \
        std::cerr << "Assertion failed at line " << __LINE__ << ": " #x "\n"; \
        std::exit(1); \
    } \
    ++checks; \
} while (0)

std::uint32_t Known(std::uint8_t cls, std::set<std::uint32_t> const& book)
{
    return fx::KnownRunCcForClass(cls, [&book](std::uint32_t spell) { return book.count(spell) != 0; });
}

constexpr std::uint32_t Bit(DungeonRun::CcFamily family)
{
    return DungeonRun::CcBit(family);
}

// A class knows exactly the family it has a rank of, and carries no other family of its own.
void CheckOnly(std::uint8_t cls, std::set<std::uint32_t> const& book, std::uint32_t expected)
{
    std::uint32_t const known = Known(cls, book);
    CHECK(known == expected);
    CHECK((known & ~expected) == 0);
}

void TestPriest()
{
    CheckOnly(fx::kClassPriest, {9484}, Bit(DungeonRun::CcFamily::Shackle));
    CheckOnly(fx::kClassPriest, {10955}, Bit(DungeonRun::CcFamily::Shackle));
    CheckOnly(fx::kClassPriest, {}, 0);
    // Nothing else's family, even with its spells in the book.
    CheckOnly(fx::kClassPriest, {118, 6770, 5782, 2637, 1499, 20066}, 0);
}

void TestWarlock()
{
    CheckOnly(fx::kClassWarlock, {710}, Bit(DungeonRun::CcFamily::Banish));
    CheckOnly(fx::kClassWarlock, {5782}, Bit(DungeonRun::CcFamily::Fear));
    CheckOnly(fx::kClassWarlock, {710, 6215}, Bit(DungeonRun::CcFamily::Banish) | Bit(DungeonRun::CcFamily::Fear));
    CheckOnly(fx::kClassWarlock, {}, 0);
    CheckOnly(fx::kClassWarlock, {118, 9484, 6770, 2637, 1499, 20066}, 0);
}

void TestRogue()
{
    CheckOnly(fx::kClassRogue, {6770}, Bit(DungeonRun::CcFamily::Sap));
    CheckOnly(fx::kClassRogue, {11297}, Bit(DungeonRun::CcFamily::Sap));
    CheckOnly(fx::kClassRogue, {}, 0);
    CheckOnly(fx::kClassRogue, {118, 9484, 710, 5782, 2637, 1499, 1513, 20066}, 0);
}

void TestDruid()
{
    CheckOnly(fx::kClassDruid, {2637}, Bit(DungeonRun::CcFamily::Hibernate));
    CheckOnly(fx::kClassDruid, {18658}, Bit(DungeonRun::CcFamily::Hibernate));
    CheckOnly(fx::kClassDruid, {}, 0);
    CheckOnly(fx::kClassDruid, {118, 9484, 710, 5782, 6770, 1499, 20066}, 0);
}

void TestHunter()
{
    CheckOnly(fx::kClassHunter, {1499}, Bit(DungeonRun::CcFamily::FreezingTrap));
    CheckOnly(fx::kClassHunter, {1513}, Bit(DungeonRun::CcFamily::ScareBeast));
    CheckOnly(fx::kClassHunter, {1499, 14327},
        Bit(DungeonRun::CcFamily::FreezingTrap) | Bit(DungeonRun::CcFamily::ScareBeast));
    CheckOnly(fx::kClassHunter, {}, 0);
    CheckOnly(fx::kClassHunter, {118, 9484, 710, 5782, 6770, 2637, 20066}, 0);
    // The trap's effect aura is not the trap the bot learns.
    CheckOnly(fx::kClassHunter, {3355}, 0);
}

void TestPaladin()
{
    CheckOnly(fx::kClassPaladin, {20066}, Bit(DungeonRun::CcFamily::Repentance));
    CheckOnly(fx::kClassPaladin, {51558}, Bit(DungeonRun::CcFamily::Repentance));
    CheckOnly(fx::kClassPaladin, {}, 0);
    CheckOnly(fx::kClassPaladin, {118, 9484, 710, 5782, 6770, 2637, 1499, 1513}, 0);
}

// A mage's Polymorph is MemberFact::polymorph, not a class family: no spell makes a mage carry a bit here, and a class
// with no run family of its own carries none.
void TestNoFamilyClasses()
{
    std::set<std::uint32_t> const everyFamily = {118, 9484, 710, 5782, 6770, 2637, 1499, 1513, 20066};
    CHECK(Known(8, everyFamily) == 0);   // mage
    CHECK(Known(1, everyFamily) == 0);   // warrior
    CHECK(Known(7, everyFamily) == 0);   // shaman
    CHECK(Known(0, everyFamily) == 0);   // no class
}

// MemberCc adds the mage's Polymorph bit to the class families, and only while the member carries it.
void TestMemberCcAddsPolymorph()
{
    DungeonRun::MemberFact mage;
    mage.polymorph = true;
    mage.cc = Known(8, {118});
    CHECK(DungeonRun::MemberCc(mage) == Bit(DungeonRun::CcFamily::Polymorph));

    DungeonRun::MemberFact priest;
    priest.cc = Known(fx::kClassPriest, {9484});
    CHECK(DungeonRun::MemberCc(priest) == Bit(DungeonRun::CcFamily::Shackle));
    priest.polymorph = true;
    CHECK(DungeonRun::MemberCc(priest) ==
        (Bit(DungeonRun::CcFamily::Shackle) | Bit(DungeonRun::CcFamily::Polymorph)));
}
}

int main()
{
    TestPriest();
    TestWarlock();
    TestRogue();
    TestDruid();
    TestHunter();
    TestPaladin();
    TestNoFamilyClasses();
    TestMemberCcAddsPolymorph();
    std::cout << "RESULT: PASS (" << checks << " checks)\n";
    return 0;
}
