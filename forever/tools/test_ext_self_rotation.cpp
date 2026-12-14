// g++ -std=c++20 -Iforever/src forever/tools/test_ext_self_rotation.cpp && ./a.out [path of class-spells.csv]
// (MSVC: cl /std:c++20 /EHsc /I forever\src). Run from the module root: every spell name of the tables must exist for its class.
#include "host/ext/TbExtSelfRotationPure.h"

#include <cstdio>
#include <fstream>
#include <set>
#include <string>
#include <vector>

using namespace TortoiseBots::ext::self;

static int failed = 0, checks = 0;
#define CHECK(x) do { ++checks; if (!(x)) { ++failed; std::printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

static std::string ClassName(std::uint8_t cls)
{
    switch (cls)
    {
        case kWarrior: return "warrior"; case kPaladin: return "paladin"; case kHunter: return "hunter";
        case kRogue: return "rogue"; case kPriest: return "priest"; case kShaman: return "shaman";
        case kMage: return "mage"; case kWarlock: return "warlock"; default: return "druid";
    }
}

static std::set<std::string> s_names;

static void Known(std::uint8_t cls, std::string_view spell)
{
    std::string key = ClassName(cls) + ",";
    for (char c : spell)
        key += (c >= 'A' && c <= 'Z') ? char(c + 32) : c;
    // The audit lists the curse under its hotfix name; TbSpellHelpers::SpellName gives the Classic one.
    if (key == "warlock,curse of agony")
        key = "warlock,bane of agony";
    ++checks;
    if (!s_names.count(key))
    {
        ++failed;
        std::printf("FAIL unknown spell %s\n", key.c_str());
    }
}

static char const* First(Facts const& f, Kind kind)
{
    for (Rule const& r : kRules)
        if (r.kind == kind && Allows(r, f))
            return r.spell.data();
    return "";
}

int main(int argc, char** argv)
{
    std::ifstream csv(argc > 1 ? argv[1] : "forever/data/spell-audit/class-spells.csv");
    for (std::string line; std::getline(csv, line);)
    {
        std::size_t const a = line.find(','), b = line.find(',', a + 1);
        if (a != std::string::npos && b != std::string::npos)
            s_names.insert(line.substr(0, b));
    }
    CHECK(s_names.size() > 500);
    for (Rule const& r : kRules) Known(r.cls, r.spell);
    for (HealRule const& r : kHeals) Known(r.cls, r.spell);
    for (CureRule const& r : kCures) Known(r.cls, r.spell);
    for (RaiseRule const& r : kRaises) Known(r.cls, r.spell);
    for (TotemRule const& r : kTotems) Known(kShaman, r.spell);
    for (SealRule const& r : kSeals) Known(kPaladin, r.spell);

    // Each role a class may play has something to do to a target in the form it fights in.
    for (std::uint8_t cls : { 1, 2, 3, 4, 5, 7, 8, 9, 11 })
        for (Role role : { Role::Tank, Role::Healer, Role::Dps })
        {
            if (!RoleAllowed(cls, role))
                continue;
            for (std::uint8_t tree = 0; tree < 3; ++tree)
            {
                Facts f;
                f.cls = cls; f.role = role; f.tree = tree; f.features = kDefault;
                f.inCombat = f.hasTarget = true; f.power = 100;
                if (cls == kDruid)
                    f.form = role == Role::Tank ? kBear : role == Role::Dps && tree == 1 ? kCat : kNoForm;
                CHECK(*First(f, Kind::Attack));
                f.features &= ~std::uint32_t(kCombat);
                for (Rule const& r : kRules)
                    if (AtEnemy(r))
                        CHECK(!Allows(r, f));
            }
        }

    Facts w;
    w.cls = kWarrior; w.role = Role::Tank; w.tree = 2; w.features = kDefault; w.inCombat = w.hasTarget = true; w.targetOnMe = true;
    CHECK(!*First(w, Kind::Taunt));
    w.targetOnMe = false; w.targetOnOther = true;
    CHECK(std::string(First(w, Kind::Taunt)) == "Taunt");
    w.features &= ~std::uint32_t(kTaunt);
    CHECK(!*First(w, Kind::Taunt));
    w.role = Role::Dps; w.targetHp = 15;
    CHECK(std::string(First(w, Kind::Attack)) == "Execute");
    CHECK(!*First(w, Kind::Cooldown));
    w.worthCooldown = true;
    CHECK(std::string(First(w, Kind::Cooldown)) == "Bloodrage");
    w.hasTarget = false;
    CHECK(!*First(w, Kind::Attack) && !*First(w, Kind::Cooldown) && *First(w, Kind::Buff));

    Facts rogue;
    rogue.cls = kRogue; rogue.features = kDefault; rogue.hasTarget = true; rogue.form = kStealthed;
    CHECK(std::string(First(rogue, Kind::Attack)) == "Ambush");
    rogue.form = kNoForm;
    CHECK(std::string(First(rogue, Kind::Attack)) != "Ambush");

    CHECK(FittingRank(std::vector<int>{ 100, 300, 600, 900 }, 250, true) == 1);
    CHECK(FittingRank(std::vector<int>{ 100, 300, 600, 900 }, 50, true) == 1);
    CHECK(FittingRank(std::vector<int>{ 100, 300, 600, 900 }, 5000, true) == 3);
    CHECK(FittingRank(std::vector<int>{ 100, 300, 600, 900 }, 50, false) == 3);
    CHECK(FittingRank(std::vector<int>{}, 50, true) == -1);

    CHECK(HealScore({ 25, false, false }) < HealScore({ 35, true, true }));
    CHECK(HealScore({ 70, true, false }) < HealScore({ 60, false, false }));
    CHECK(HealScore({ 20, false, true }) < HealScore({ 20, false, false }));
    CHECK(CureMask(kDispel) == kCureMagic && CureMask(kCleanse) == 14 && CureMask(0) == 0);
    CHECK(LeaveFormBelow(kPriest, Role::Healer, kShadow) == 51 && LeaveFormBelow(kPriest, Role::Dps, kNoForm) == 0);
    CHECK(LeaveFormBelow(kDruid, Role::Healer, kCat) == 75 && LeaveFormBelow(kDruid, Role::Dps, kCat) == 51);
    CHECK(LeaveFormBelow(kDruid, Role::Tank, kBear) == 0 && LeaveFormBelow(kDruid, Role::Dps, kStealthed) == 0);
    CHECK(OwnHealBelow(kPriest, Role::Dps, true, 30) == 51 && OwnHealBelow(kPriest, Role::Dps, false, 30) == 30);
    CHECK(OwnHealBelow(kPaladin, Role::Dps, true, 30) == 30);
    std::printf("%s: %d checks\n", failed ? "FAILED" : "OK", checks);
    return failed != 0;
}
