#pragma once

#include <charconv>
#include <cstdint>
#include <sstream>
#include <string>
#include <string_view>

namespace TortoiseBots::self
{
struct Features
{
    bool combat = true;
    bool heal = true;
    bool autoattack = true;
    bool engage = true;
    bool aoe = true;
    bool taunt = true;
    bool resurrect = true;
    bool dispel = true;
    bool cleanse = true;
    bool pet = true;
    bool autobuff = true;
    bool targeting = true;
    bool autodefense = true;
    bool interrupt = true;
    bool cooldowns = true;
    bool healself = true;
    bool healgroup = true;
    bool healraid = true;
    bool manamanagement = true;
    bool threat = true;
    bool aggro = true;
    bool aoeaggro = true;
    bool dotmanagement = true;
    bool trinkets = true;
    bool move = false;
    bool npc = false;
    bool loot = false;
    bool autopotion = false;
    bool autorecovery = false;
    bool facing = false;
    bool avoidance = false;
    bool pull = false;
};

struct Switch
{
    std::string_view name;
    bool Features::*field;
    std::uint32_t bit;
    std::string_view group;
};

// Preserve the original feature numbers. Reject unknown or retired bits, even in stored profiles.
inline constexpr Switch Switches[] = {
    {"combat", &Features::combat, 1u, "combat"},
    {"heal", &Features::heal, 2u, "healer"},
    {"autoattack", &Features::autoattack, 64u, "general"},
    {"engage", &Features::engage, 128u, "combat"},
    {"aoe", &Features::aoe, 256u, "combat"},
    {"taunt", &Features::taunt, 512u, "tank"},
    {"resurrect", &Features::resurrect, 1024u, "healer"},
    {"dispel", &Features::dispel, 2048u, "healer"},
    {"cleanse", &Features::cleanse, 4096u, "healer"},
    {"pet", &Features::pet, 8192u, "dps"},
    {"autobuff", &Features::autobuff, 16384u, "general"},
    {"targeting", &Features::targeting, 131072u, "general"},
    {"autodefense", &Features::autodefense, 524288u, "general"},
    {"interrupt", &Features::interrupt, 1048576u, "general"},
    {"cooldowns", &Features::cooldowns, 2097152u, "combat"},
    {"healself", &Features::healself, 4194304u, "healer"},
    {"healgroup", &Features::healgroup, 8388608u, "healer"},
    {"healraid", &Features::healraid, 16777216u, "healer"},
    {"manamanagement", &Features::manamanagement, 33554432u, "healer"},
    {"threat", &Features::threat, 67108864u, "combat"},
    {"aggro", &Features::aggro, 134217728u, "tank"},
    {"aoeaggro", &Features::aoeaggro, 268435456u, "tank"},
    {"dotmanagement", &Features::dotmanagement, 536870912u, "dps"},
    {"trinkets", &Features::trinkets, 2147483648u, "general"},
};

// Sensitive actions are session-only. Only a named switch may arm them.
inline constexpr Switch ExtraSwitches[] = {
    {"move", &Features::move, 8u, "general"},
    {"npc", &Features::npc, 16u, "general"},
    {"loot", &Features::loot, 32u, "general"},
    {"autopotion", &Features::autopotion, 32768u, "general"},
    {"autorecovery", &Features::autorecovery, 65536u, "general"},
    {"facing", &Features::facing, 262144u, "general"},
    {"avoidance", &Features::avoidance, 1073741824u, "general"},
    {"pull", &Features::pull, 4u, "combat"},
};

inline constexpr std::uint32_t Mask(Features const& features)
{
    std::uint32_t result = 0;
    for (Switch const& feature : Switches)
        if (features.*feature.field)
            result |= feature.bit;
    for (Switch const& feature : ExtraSwitches)
        if (features.*feature.field)
            result |= feature.bit;
    return result;
}

inline bool SetMask(Features& features, std::uint32_t mask)
{
    if ((mask & ~Mask(Features{})) & ~Mask(features))
        return false;
    for (Switch const& feature : Switches)
        features.*feature.field = (mask & feature.bit) != 0;
    for (Switch const& feature : ExtraSwitches)
        features.*feature.field = (mask & feature.bit) != 0;
    return true;
}
inline bool CanHealTarget(Features const& options, bool self, bool inParty, bool pet)
{
    if (!options.heal || (pet && !options.pet))
        return false;
    if (self && !pet)
        return options.healself;
    return inParty ? options.healgroup : options.healraid;
}

struct Settings
{
    Features features;
    bool active = false;
    bool plan = false;
    std::string role = "auto";
    std::string mode = "auto";
};

inline bool CanPlay(unsigned cls, std::string_view role)
{
    if (role == "auto" || role == "dps")
        return true;
    if (role == "tank")
        return cls == 1 || cls == 2 || cls == 11;
    if (role == "heal" || role == "healer")
        return cls == 2 || cls == 5 || cls == 7 || cls == 11;
    return false;
}

inline bool Change(Settings& settings, unsigned cls, std::string_view verb, std::string_view arg)
{
    if (verb == "role" && CanPlay(cls, arg))
        settings.role = arg == "heal" ? "healer" : arg;
    else if (verb == "on" && (arg.empty() || CanPlay(cls, arg)))
    {
        if (!arg.empty())
            settings.role = arg == "heal" ? "healer" : arg;
        settings.active = true;
    }
    else if (verb == "off" && arg.empty())
        settings.active = false;
    else if (arg == "on" || arg == "off")
    {
        for (Switch const& feature : ExtraSwitches)
            if (verb == feature.name)
            {
                settings.features.*feature.field = arg == "on";
                settings.mode = "custom";
                return true;
            }
        for (Switch const& feature : Switches)
            if (verb == feature.name)
            {
                settings.features.*feature.field = arg == "on";
                settings.mode = "custom";
                return true;
            }
        return false;
    }
    else if (verb == "reset" && arg.empty())
        settings = {};
    else
        return false;
    return true;
}

inline bool MayAssist(bool inCombat, bool casting, bool hostileSelected, bool engaged)
{
    return inCombat && !casting && (!hostileSelected || engaged);
}
}
