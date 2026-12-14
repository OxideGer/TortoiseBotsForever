// The rules of the opt-in assistance a player runs on the own character, without the core: the 32 feature bits of the client
// panel, modes, roles, the command words shared by `.bot self` and the `selfpanel` verb, the reply bodies and the profile row.
// Standalone test: forever/tools/test_ext_self.cpp.
#pragma once

#include <array>
#include <charconv>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace TortoiseBots::ext::self
{
// The panel's bit numbers (Core.lua, ns.FEATURES). They never change: profiles store the mask.
enum Feature : std::uint32_t
{
    kCombat         = 1u,
    kHeal           = 2u,
    kPull           = 4u,
    kMove           = 8u,
    kNpc            = 16u,
    kLoot           = 32u,
    kAutoAttack     = 64u,
    kEngage         = 128u,
    kAoe            = 256u,
    kTaunt          = 512u,
    kResurrect      = 1024u,
    kDispel         = 2048u,
    kCleanse        = 4096u,
    kPet            = 8192u,
    kAutoBuff       = 16384u,
    kAutoPotion     = 32768u,
    kAutoRecovery   = 65536u,
    kTargeting      = 131072u,
    kFacing         = 262144u,
    kAutoDefense    = 524288u,
    kInterrupt      = 1048576u,
    kCooldowns      = 2097152u,
    kHealSelf       = 4194304u,
    kHealGroup      = 8388608u,
    kHealRaid       = 16777216u,
    kManaManagement = 33554432u,
    kThreat         = 67108864u,
    kAggro          = 134217728u,
    kAoeAggro       = 268435456u,
    kDotManagement  = 536870912u,
    kAvoidance      = 1073741824u,
    kTrinkets       = 2147483648u
};

struct FeatureInfo
{
    std::string_view key;
    std::uint32_t bit;
    std::uint32_t needs;   // the feature without which this one does nothing
    bool optIn;            // session only: never in a preset or a profile
};

inline constexpr std::array<FeatureInfo, 32> kFeatures = { {
    { "combat", kCombat, 0, false },
    { "heal", kHeal, 0, false },
    { "pull", kPull, kCombat, true },
    { "move", kMove, 0, true },
    { "npc", kNpc, 0, true },
    { "loot", kLoot, 0, true },
    { "autoattack", kAutoAttack, kCombat, false },
    { "engage", kEngage, kCombat, false },
    { "aoe", kAoe, kCombat, false },
    { "taunt", kTaunt, kCombat, false },
    { "resurrect", kResurrect, 0, false },
    { "dispel", kDispel, 0, false },
    { "cleanse", kCleanse, 0, false },
    { "pet", kPet, 0, false },
    { "autobuff", kAutoBuff, 0, false },
    { "autopotion", kAutoPotion, 0, true },
    { "autorecovery", kAutoRecovery, 0, true },
    { "targeting", kTargeting, 0, false },
    { "facing", kFacing, 0, true },
    { "autodefense", kAutoDefense, 0, false },
    { "interrupt", kInterrupt, 0, false },
    { "cooldowns", kCooldowns, 0, false },
    { "healself", kHealSelf, kHeal, false },
    { "healgroup", kHealGroup, kHeal, false },
    { "healraid", kHealRaid, kHeal, false },
    { "manamanagement", kManaManagement, 0, false },
    { "threat", kThreat, 0, false },
    { "aggro", kAggro, kTargeting, false },
    { "aoeaggro", kAoeAggro, 0, false },
    { "dotmanagement", kDotManagement, 0, false },
    { "avoidance", kAvoidance, kMove, true },
    { "trinkets", kTrinkets, 0, false },
} };

constexpr std::uint32_t SumBits(bool optIn)
{
    std::uint32_t mask = 0;
    for (FeatureInfo const& f : kFeatures)
        if (f.optIn == optIn)
            mask |= f.bit;
    return mask;
}

inline constexpr std::uint32_t kOptIns = SumBits(true);
inline constexpr std::uint32_t kDefault = SumBits(false);

inline FeatureInfo const* FindFeature(std::string_view key)
{
    for (FeatureInfo const& f : kFeatures)
        if (f.key == key)
            return &f;
    return nullptr;
}

// The switches that do something: one whose base feature is off does nothing, but keeps its own bit.
inline std::uint32_t Effective(std::uint32_t mask)
{
    for (int pass = 0; pass < 2; ++pass)
        for (FeatureInfo const& f : kFeatures)
            if (f.needs && !(mask & f.needs))
                mask &= ~f.bit;
    return mask;
}

enum class Mode : std::uint8_t { Auto, Combat, Raid, Custom };
enum class Role : std::uint8_t { Auto, Tank, Healer, Dps };

inline constexpr std::array<std::string_view, 4> kModeNames = { "auto", "combat", "raid", "custom" };
inline constexpr std::array<std::string_view, 4> kRoleNames = { "auto", "tank", "healer", "dps" };

inline std::string_view Name(Mode mode) { return kModeNames[std::size_t(mode)]; }
inline std::string_view Name(Role role) { return kRoleNames[std::size_t(role)]; }

inline bool ParseMode(std::string_view word, Mode& out)
{
    for (std::size_t i = 0; i < kModeNames.size(); ++i)
        if (kModeNames[i] == word)
        {
            out = Mode(i);
            return true;
        }
    return false;
}

inline bool ParseRole(std::string_view word, Role& out)
{
    if (word == "heal")
        word = "healer";
    for (std::size_t i = 0; i < kRoleNames.size(); ++i)
        if (kRoleNames[i] == word)
        {
            out = Role(i);
            return true;
        }
    return false;
}

inline bool ParsePreset(std::string_view word, Mode& out)
{
    if (word == "solo")
        out = Mode::Auto;
    else if (word == "dungeon")
        out = Mode::Combat;
    else if (word == "raid")
        out = Mode::Raid;
    else
        return false;
    return true;
}

// What a mode switches on; Custom has no set of its own.
inline std::uint32_t ModeMask(Mode mode)
{
    switch (mode)
    {
        case Mode::Combat:
            return kDefault & ~std::uint32_t(kResurrect);
        case Mode::Raid:
            return kDefault & ~std::uint32_t(kResurrect | kTargeting | kTaunt | kAggro | kAoeAggro);
        default:
            return kDefault;
    }
}

// Class ids of the core (SharedDefines.h Classes).
enum ClassId : std::uint8_t
{
    kWarrior = 1, kPaladin = 2, kHunter = 3, kRogue = 4, kPriest = 5, kShaman = 7, kMage = 8, kWarlock = 9, kDruid = 11
};

inline bool RoleAllowed(std::uint8_t cls, Role role)
{
    switch (role)
    {
        case Role::Tank:
            return cls == kWarrior || cls == kPaladin || cls == kDruid;
        case Role::Healer:
            return cls == kPaladin || cls == kPriest || cls == kShaman || cls == kDruid;
        default:
            return true;
    }
}

// The role the talents give: `tab` is the talent tree with most points (0-2).
inline Role RoleOfSpec(std::uint8_t cls, std::uint8_t tab)
{
    switch (cls)
    {
        case kWarrior:
            return tab == 2 ? Role::Tank : Role::Dps;
        case kPaladin:
            return tab == 0 ? Role::Healer : tab == 1 ? Role::Tank : Role::Dps;
        case kPriest:
            return tab == 2 ? Role::Dps : Role::Healer;
        case kShaman:
        case kDruid:
            return tab == 2 ? Role::Healer : Role::Dps;
        default:
            return Role::Dps;
    }
}

struct Settings
{
    bool attached = false;
    bool plan = false;
    Mode mode = Mode::Auto;
    Role role = Role::Auto;
    std::uint32_t features = kDefault;

    void DropSession()
    {
        features &= ~kOptIns;
        plan = false;
    }
    bool operator==(Settings const&) const = default;
};

enum class Answer : std::uint8_t { State, Group, Help, Error, Profile };
enum class ProfileOp : std::uint8_t { List, Save, Load, Delete };

struct Outcome
{
    Answer answer = Answer::State;
    std::string error;
    bool pull = false;          // run the single pull, then answer the state
    bool stopped = false;       // off or reset
    ProfileOp op = ProfileOp::List;
    std::string name;
};

inline constexpr std::size_t kMaxProfiles = 8;
inline constexpr std::size_t kMaxProfileName = 24;

inline bool ValidProfileName(std::string_view name)
{
    if (name.empty() || name.size() > kMaxProfileName || name == "none")
        return false;
    for (char c : name)
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-'))
            return false;
    return true;
}

inline std::vector<std::string> Words(std::string_view text)
{
    std::vector<std::string> out;
    std::string word;
    for (char c : text)
    {
        if (c == ' ' || c == '\t')
        {
            if (!word.empty())
                out.push_back(std::move(word));
            word.clear();
            continue;
        }
        word += (c >= 'A' && c <= 'Z') ? char(c - 'A' + 'a') : c;
    }
    if (!word.empty())
        out.push_back(std::move(word));
    return out;
}

template <class T>
bool ParseNumber(std::string_view text, T& out)
{
    if (text.empty())
        return false;
    auto const [end, error] = std::from_chars(text.data(), text.data() + text.size(), out);
    return error == std::errc() && end == text.data() + text.size();
}

inline Outcome Fail(std::string_view code)
{
    Outcome out;
    out.answer = Answer::Error;
    out.error = std::string(code);
    return out;
}

// One command of either channel. `settings` changes only when the whole command is valid.
inline Outcome Apply(Settings& settings, std::string_view command, std::uint8_t cls)
{
    std::vector<std::string> const words = Words(command);
    Outcome out;
    if (words.empty())
        return out;
    Settings next = settings;
    std::string const& verb = words[0];
    auto const none = [&] { return words.size() == 1; };
    auto const one = [&] { return words.size() == 2; };

    auto switchFeature = [&](FeatureInfo const& f, bool on)
    {
        if (f.bit == kPull)
        {
            out.pull = out.pull || on;   // a single action, never a state
            return;
        }
        std::uint32_t const before = next.features;
        next.features = on ? (next.features | f.bit) : (next.features & ~f.bit);
        if (!f.optIn && before != next.features)
            next.mode = Mode::Custom;
    };

    if (verb == "status")
    {
        if (one() && words[1] == "raid")
            out.answer = Answer::Group;
        else if (!none())
            return Fail("usage");
        return out;
    }
    if (verb == "help" && none())
    {
        out.answer = Answer::Help;
        return out;
    }
    if (verb == "profile")
    {
        out.answer = Answer::Profile;
        if (one() && words[1] == "list")
            return out;
        if (words.size() != 3)
            return Fail("usage");
        if (words[1] == "save")
            out.op = ProfileOp::Save;
        else if (words[1] == "load")
            out.op = ProfileOp::Load;
        else if (words[1] == "delete")
            out.op = ProfileOp::Delete;
        else
            return Fail("usage");
        if (!ValidProfileName(words[2]))
            return Fail("profile-name");
        out.name = words[2];
        return out;
    }
    if (verb == "on")
    {
        if (words.size() > 2)
            return Fail("usage");
        if (one())
        {
            Role role;
            if (!ParseRole(words[1], role))
                return Fail("unknown role");
            if (!RoleAllowed(cls, role))
                return Fail("role not possible for your class");
            next.role = role;
        }
        next.attached = true;
    }
    else if (verb == "off" && none())
    {
        next.attached = false;
        next.DropSession();
        out.stopped = true;
    }
    else if (verb == "reset" && none())
    {
        next = Settings{};
        out.stopped = true;
    }
    else if (verb == "role" && one())
    {
        Role role;
        if (!ParseRole(words[1], role))
            return Fail("unknown role");
        if (!RoleAllowed(cls, role))
            return Fail("role not possible for your class");
        next.role = role;
    }
    else if ((verb == "mode" || verb == "preset") && one())
    {
        Mode mode;
        if (!(verb == "mode" ? ParseMode(words[1], mode) : ParsePreset(words[1], mode)))
            return Fail("unknown mode");
        next.mode = mode;
        if (mode != Mode::Custom)
            next.features = ModeMask(mode);
    }
    else if (verb == "plan" && one() && (words[1] == "on" || words[1] == "off"))
        next.plan = words[1] == "on";
    else if (verb == "set" && one())
    {
        std::uint32_t mask = 0;
        if (!ParseNumber(words[1], mask))
            return Fail("unknown feature");
        // A mask never switches an opt-in on: those are confirmed one by one.
        mask &= ~(kOptIns & ~next.features);
        if ((mask & kDefault) != (next.features & kDefault))
            next.mode = Mode::Custom;
        next.features = mask;
    }
    else if (verb == "set" && words.size() >= 3 && words.size() % 2 == 1)
    {
        for (std::size_t i = 1; i < words.size(); i += 2)
        {
            FeatureInfo const* f = FindFeature(words[i]);
            if (!f || (words[i + 1] != "on" && words[i + 1] != "off"))
                return Fail("unknown feature");
            switchFeature(*f, words[i + 1] == "on");
        }
    }
    else if (verb == "only" && words.size() >= 2)
    {
        std::uint32_t mask = 0;
        for (std::size_t i = 1; i < words.size(); ++i)
        {
            FeatureInfo const* f = FindFeature(words[i]);
            if (!f || f->bit == kPull)
                return Fail("unknown feature");
            mask |= f->bit;
        }
        next.features = mask;
        next.mode = Mode::Custom;
    }
    else if (FeatureInfo const* f = FindFeature(verb); f && one() && (words[1] == "on" || words[1] == "off"))
        switchFeature(*f, words[1] == "on");
    else
        return Fail(FindFeature(verb) ? "usage" : "unknown command");

    if (out.pull && (!next.attached || !(next.features & kCombat)))
        return Fail("pull-unavailable");
    settings = next;
    return out;
}

inline std::string StateBody(Settings const& s)
{
    std::string body = s.attached ? "attached=1" : "attached=0";
    body += " marked=0 keys=client mode=";
    body += Name(s.mode);
    body += " role=";
    body += Name(s.role);
    body += s.plan ? " plan=1" : " plan=0";
    body += " features=" + std::to_string(s.features);
    return body;
}

struct GroupView
{
    std::string_view group = "none";   // raid, party, none
    int members = 0, online = 0, alive = 0, dead = 0, subgroup = 0;
    std::string mainTank, mainAssist;  // empty: nobody
    std::string focus, rule, kick;     // empty: "-"
};

// One value of a body: no blank, no separator, so a word stays a word.
inline std::string BodyWord(std::string_view text)
{
    std::string out;
    for (char c : text)
        if (static_cast<unsigned char>(c) > ' ' && c != '|' && c != '=')
            out += c;
    return out.empty() ? "-" : out;
}

// What a body may take of the 255 bytes of a line beside "TBM:SELF|<nine digits>|profiles|".
inline constexpr std::size_t kMaxBody = 255 - 28;

inline std::string GroupBody(Settings const& s, GroupView const& v)
{
    std::string body = "group=" + std::string(v.group);
    body += " members=" + std::to_string(v.members) + " online=" + std::to_string(v.online);
    body += " alive=" + std::to_string(v.alive) + " dead=" + std::to_string(v.dead);
    body += " subgroup=" + std::to_string(v.subgroup);
    body += " maintank=" + BodyWord(v.mainTank) + " mainassist=" + BodyWord(v.mainAssist);
    body += " mode=" + std::string(Name(s.mode)) + " role=" + std::string(Name(s.role));
    body += s.plan ? " plan=1" : " plan=0";
    body += " focus=" + BodyWord(v.focus) + " rule=" + BodyWord(v.rule) + " kick=" + BodyWord(v.kick);
    if (body.size() > kMaxBody && !v.mainAssist.empty())
    {
        // Four names of twelve two-byte letters do not fit; the main assist is the one no rule uses.
        GroupView shorter = v;
        shorter.mainAssist.clear();
        return GroupBody(s, shorter);
    }
    return body;
}

inline std::string ProfilesBody(std::vector<std::string> const& names)
{
    if (names.empty())
        return "none";
    std::string body;
    for (std::string const& name : names)
        body += (body.empty() ? "" : " ") + name;
    return body;
}

struct Profile
{
    std::string name;
    std::uint8_t mode = 0;
    std::uint8_t role = 0;
    std::uint32_t features = kDefault;
};

inline Profile ProfileOf(std::string_view name, Settings const& s)
{
    return Profile{ std::string(name), std::uint8_t(s.mode), std::uint8_t(s.role), s.features & ~kOptIns };
}

// A stored row put into effect: whether the assistance runs does not change, opt-ins and the plan end. False when the row does
// not fit this class or holds values nobody wrote.
inline bool LoadProfile(Settings& s, Profile const& p, std::uint8_t cls)
{
    if (p.mode > std::uint8_t(Mode::Custom) || p.role > std::uint8_t(Role::Dps) || !RoleAllowed(cls, Role(p.role)))
        return false;
    s.mode = Mode(p.mode);
    s.role = Role(p.role);
    s.features = p.features;
    s.DropSession();
    return true;
}

// The word after `.bot lazy`.
inline bool ParseLazyRole(std::string_view word, Role& out)
{
    if (word.empty())
    {
        out = Role::Auto;
        return true;
    }
    return ParseRole(word, out);
}
}
