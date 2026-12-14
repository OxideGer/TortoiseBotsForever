// g++ -std=c++20 -Iforever/src forever/tools/test_ext_self.cpp && ./a.out   (MSVC: cl /std:c++20 /EHsc /I forever\src)
#include "host/ext/TbExtSelfPure.h"

#include <cstdio>

using namespace TortoiseBots::ext::self;

static int failed = 0, checks = 0;
#define CHECK(x) do { ++checks; if (!(x)) { ++failed; std::printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

static void Masks()
{
    CHECK((kDefault | kOptIns) == 4294967295u);
    CHECK(kDefault == 3220864963u);
    CHECK((kDefault & kOptIns) == 0);
    std::uint32_t seen = 0;
    int optIns = 0;
    for (FeatureInfo const& f : kFeatures)
    {
        CHECK(f.bit && !(f.bit & (f.bit - 1)) && !(seen & f.bit));
        seen |= f.bit;
        optIns += f.optIn;
        CHECK(FindFeature(f.key) == &f);
    }
    CHECK(optIns == 8);
    CHECK(!(Effective(kDefault & ~std::uint32_t(kCombat)) & (kAutoAttack | kEngage | kAoe | kTaunt)));
    CHECK(Effective(kDefault & ~std::uint32_t(kCombat)) & kHeal);
    CHECK(!(Effective(kAvoidance) & kAvoidance));
    CHECK(Effective(kDefault) == kDefault);
    CHECK(ModeMask(Mode::Auto) == kDefault);
    CHECK(ModeMask(Mode::Combat) == kDefault - kResurrect);
    CHECK(ModeMask(Mode::Raid) == kDefault - kResurrect - kTargeting - kTaunt - kAggro - kAoeAggro);
}

static void Commands()
{
    Settings s;
    CHECK(StateBody(s) == "attached=0 marked=0 keys=client mode=auto role=auto plan=0 features=3220864963");
    CHECK(Apply(s, "on TANK", kWarrior).answer == Answer::State && s.attached && s.role == Role::Tank);
    CHECK(Apply(s, "role healer", kWarrior).answer == Answer::Error && s.role == Role::Tank);
    CHECK(Apply(s, "on healer", kMage).answer == Answer::Error);
    CHECK(Apply(s, "role heal", kPriest).answer == Answer::State && s.role == Role::Healer);

    Settings before = s;
    CHECK(Apply(s, "set aoe off nonsense on", kWarrior).answer == Answer::Error && s == before);
    CHECK(Apply(s, "set aoe off taunt", kWarrior).answer == Answer::Error && s == before);
    CHECK(Apply(s, "set aoe off taunt off", kWarrior).answer == Answer::State);
    CHECK(s.features == kDefault - kAoe - kTaunt && s.mode == Mode::Custom);
    CHECK(Apply(s, "preset dungeon", kWarrior).answer == Answer::State && s.mode == Mode::Combat && s.features == ModeMask(Mode::Combat));
    CHECK(Apply(s, "mode custom", kWarrior).answer == Answer::State && s.features == ModeMask(Mode::Combat));
    CHECK(Apply(s, "only combat autoattack", kWarrior).answer == Answer::State && s.features == 65u);
    CHECK(Apply(s, "only", kWarrior).answer == Answer::Error && s.features == 65u);
    CHECK(Apply(s, "only pull", kWarrior).answer == Answer::Error);
    CHECK(Apply(s, "set 0", kWarrior).answer == Answer::State && s.features == 0);

    // A number never switches an opt-in on, but keeps one that is on; a word confirms it.
    CHECK(Apply(s, "set 4294967295", kWarrior).answer == Answer::State && s.features == kDefault);
    CHECK(Apply(s, "set 4294967296", kWarrior).answer == Answer::Error);
    CHECK(Apply(s, "set -1", kWarrior).answer == Answer::Error);
    CHECK(Apply(s, "move on", kWarrior).answer == Answer::State && (s.features & kMove));
    CHECK(Apply(s, "set " + std::to_string(kDefault | kMove | kLoot), kWarrior).answer == Answer::State);
    CHECK(s.features == (kDefault | kMove));
    CHECK(Apply(s, "plan on", kWarrior).answer == Answer::State && s.plan);
    CHECK(Apply(s, "mode raid", kWarrior).answer == Answer::State && !(s.features & kOptIns) && s.plan);

    CHECK(Apply(s, "facing on", kWarrior).answer == Answer::State);
    CHECK(Apply(s, "off", kWarrior).stopped && !s.attached && !s.plan && !(s.features & kOptIns) && s.mode == Mode::Raid);
    CHECK(Apply(s, "pull on", kWarrior).error == "pull-unavailable");
    Apply(s, "on", kWarrior);
    CHECK(Apply(s, "pull on", kWarrior).pull && !(s.features & kPull));
    Apply(s, "combat off", kWarrior);
    CHECK(Apply(s, "pull on", kWarrior).error == "pull-unavailable");
    CHECK(Apply(s, "reset", kWarrior).stopped && s == Settings{});

    CHECK(Apply(s, "status", kWarrior).answer == Answer::State);
    CHECK(Apply(s, "status raid", kWarrior).answer == Answer::Group);
    CHECK(Apply(s, "status x", kWarrior).answer == Answer::Error);
    CHECK(Apply(s, "", kWarrior).answer == Answer::State);
    CHECK(Apply(s, "help", kWarrior).answer == Answer::Help);
    CHECK(Apply(s, "aoe", kWarrior).error == "usage");
    CHECK(Apply(s, "dance on", kWarrior).error == "unknown command");
    CHECK(s == Settings{});
}

static void Profiles()
{
    CHECK(ValidProfileName("a") && ValidProfileName("raid_1-b") && ValidProfileName("abcdefghijklmnopqrstuvwx"));
    CHECK(!ValidProfileName("") && !ValidProfileName("none") && !ValidProfileName("abcdefghijklmnopqrstuvwxy"));
    CHECK(!ValidProfileName("a b") && !ValidProfileName("A") && !ValidProfileName("a'b") && !ValidProfileName("a|b"));
    Settings s;
    Outcome o = Apply(s, "profile save Test-1", kWarrior);
    CHECK(o.answer == Answer::Profile && o.op == ProfileOp::Save && o.name == "test-1");
    CHECK(Apply(s, "profile list", kWarrior).op == ProfileOp::List);
    CHECK(Apply(s, "profile load none", kWarrior).error == "profile-name");
    CHECK(Apply(s, "profile save", kWarrior).answer == Answer::Error);

    Apply(s, "on tank", kWarrior);
    Apply(s, "move on", kWarrior);
    Apply(s, "plan on", kWarrior);
    Profile p = ProfileOf("x", s);
    CHECK(!(p.features & kOptIns));
    CHECK(LoadProfile(s, p, kWarrior) && s.attached && !s.plan && !(s.features & kOptIns) && s.role == Role::Tank);
    Settings off;
    p.features |= kLoot;
    CHECK(LoadProfile(off, p, kDruid) && !off.attached && !(off.features & kOptIns));
    Settings mage;
    CHECK(!LoadProfile(mage, p, kMage) && mage == Settings{});
    p.role = 9;
    CHECK(!LoadProfile(mage, p, kWarrior));
    CHECK(ProfilesBody({}) == "none" && ProfilesBody({ "a", "b" }) == "a b");
    std::vector<std::string> const longest(kMaxProfiles, std::string(kMaxProfileName, 'x'));
    CHECK(std::string("TBM:SELF|999999999|profiles|").size() + ProfilesBody(longest).size() <= 255);
}

static void Bodies()
{
    Settings s;
    s.attached = s.plan = true;
    s.mode = Mode::Combat;
    s.role = Role::Healer;
    GroupView v;
    CHECK(GroupBody(s, v) == "group=none members=0 online=0 alive=0 dead=0 subgroup=0 maintank=- mainassist=- mode=combat role=healer plan=1 focus=- rule=- kick=-");
    // Twelve two-byte characters are the longest name.
    std::string name;
    for (int i = 0; i < 12; ++i)
        name += "\xC3\xA4";
    v = { "party", 40, 40, 40, 40, 8, name, name, name, "999999", name };
    std::string const body = GroupBody(s, v);
    CHECK(body.find("features=") == std::string::npos && body.find('|') == std::string::npos);
    CHECK(std::string("TBM:SELF|999999999|group|").size() + body.size() <= 255);
    CHECK(BodyWord("a b|c=d") == "abcd" && BodyWord("") == "-");
    CHECK(RoleOfSpec(kWarrior, 2) == Role::Tank && RoleOfSpec(kPaladin, 0) == Role::Healer && RoleOfSpec(kPriest, 2) == Role::Dps);
    CHECK(RoleOfSpec(kDruid, 1) == Role::Dps && RoleOfSpec(kHunter, 2) == Role::Dps);
    Role r;
    CHECK(ParseLazyRole("", r) && r == Role::Auto && ParseLazyRole("heal", r) && r == Role::Healer && !ParseLazyRole("x", r));
}

int main()
{
    Masks();
    Commands();
    Profiles();
    Bodies();
    std::printf("%s: %d checks\n", failed ? "FAILED" : "OK", checks);
    return failed != 0;
}
