// The dungeon list of the older panels and what a group still lacks, without the core (TbExtLegacyFinder.cpp is the live half).
// Tested standalone by forever/tools/test_ext_legacy.cpp.
#pragma once

#include <cstdint>
#include <string_view>
#include <vector>

namespace TortoiseBots::ext::legacy
{
struct DungeonRow
{
    std::string_view word;
    std::string_view name;
    std::uint8_t minLevel, maxLevel;
    std::uint32_t map;
    std::uint32_t entrance;       // the area trigger at the instance portal, or the safe location inside for the dungeons without one
    bool safeLocation = false;
    std::uint8_t size = 5;
};

inline constexpr DungeonRow kDungeons[] = {
    { "rfc", "Ragefire Chasm", 13, 18, 389, 2230 },
    { "hot", "Hall of Thanes", 13, 20, 3065, 1104102, true },
    { "wc", "Wailing Caverns", 15, 24, 43, 228 },
    { "rol", "Ruins of Lordaeron", 15, 22, 2999, 1104100, true },
    { "vc", "Deadmines", 17, 26, 36, 78 },
    { "sfk", "Shadowfang Keep", 20, 30, 33, 145 },
    { "bfd", "Blackfathom Deeps", 24, 32, 48, 257 },
    { "stocks", "Stormwind Stockades", 24, 32, 34, 101 },
    { "excav", "Excavation Site: Wetlands", 26, 33, 2998, 1104104, true },
    { "gnomer", "Gnomeregan", 29, 38, 90, 324 },
    { "rfk", "Razorfen Kraul", 29, 38, 47, 244 },
    { "smgy", "Scarlet Monastery: Graveyard", 30, 38, 189, 45 },
    { "smlib", "Scarlet Monastery: Library", 33, 41, 189, 614 },
    { "drowned", "The Drowned City", 35, 42, 2970, 1104120, true },
    { "smarm", "Scarlet Monastery: Armory", 36, 44, 189, 612 },
    { "smcath", "Scarlet Monastery: Cathedral", 38, 46, 189, 610 },
    { "rfd", "Razorfen Downs", 37, 46, 129, 442 },
    { "kroldok", "Krol'dok Stronghold", 40, 47, 3039, 1104122, true },
    { "ulda", "Uldaman", 41, 51, 70, 286 },
    { "zf", "Zul'Farrak", 44, 54, 209, 924 },
    { "mara", "Maraudon", 46, 55, 349, 3133 },
    { "alcaz", "Alcaz Prison", 48, 55, 2994, 1104124, true },
    { "st", "Sunken Temple", 50, 60, 109, 446 },
    { "brd", "Blackrock Depths", 52, 60, 230, 1466 },
    { "dme", "Dire Maul: East", 54, 60, 429, 3183 },
    { "lbrs", "Lower Blackrock Spire", 55, 60, 229, 1468 },
    { "blackmaw", "Blackmaw Hold", 55, 60, 2974, 1104126, true },
    { "dmw", "Dire Maul: West", 56, 60, 429, 3186 },
    { "dmn", "Dire Maul: North", 56, 60, 429, 3189 },
    { "strat", "Stratholme", 58, 60, 329, 2216 },
    { "scholo", "Scholomance", 58, 60, 289, 2567 },
    { "shapers", "The Shaper's Terrace", 58, 60, 3001, 1104128, true },
    { "ubrs", "Upper Blackrock Spire", 59, 60, 229, 1468, false, 10 },
};

inline DungeonRow const* FindDungeon(std::string_view word)
{
    for (DungeonRow const& row : kDungeons)
        if (row.word == word)
            return &row;
    return nullptr;
}

inline DungeonRow const* DungeonOfMap(std::uint32_t map)
{
    for (DungeonRow const& row : kDungeons)
        if (row.map == map)
            return &row;
    return nullptr;
}

// The dungeons for five whose range holds the level, else the nearest ones: what the panel lists for "any".
inline std::vector<DungeonRow const*> DungeonsForLevel(std::uint32_t level)
{
    std::vector<DungeonRow const*> fit, nearest;
    std::uint32_t best = ~0u;
    for (DungeonRow const& row : kDungeons)
    {
        if (row.size != 5)
            continue;
        std::uint32_t const off = level < row.minLevel ? row.minLevel - level : level > row.maxLevel ? level - row.maxLevel : 0;
        if (!off)
            fit.push_back(&row);
        if (off < best)
        {
            best = off;
            nearest.clear();
        }
        if (off == best)
            nearest.push_back(&row);
    }
    return fit.empty() ? nearest : fit;
}

inline constexpr std::uint8_t kTank = 1, kHealer = 2, kDamage = 4;

// One role of a mask: a spec that can do several counts for what it was named for, else as a damage dealer.
inline std::uint8_t OneRole(std::uint8_t mask)
{
    if (mask == kTank || mask == kHealer)
        return mask;
    if (mask & kDamage)
        return kDamage;
    return mask & kTank ? kTank : mask & kHealer ? kHealer : kDamage;
}

inline std::uint8_t RoleOfWord(std::string_view word)
{
    return word == "tank" ? kTank : word == "healer" || word == "heal" ? kHealer : word == "dps" || word == "damage" ? kDamage : 0;
}

// The roles that fill a group of `size`: the tanks and healers it lacks first, damage dealers for the seats left.
inline std::vector<std::uint8_t> MissingRoles(std::vector<std::uint8_t> const& members, std::uint32_t size)
{
    std::vector<std::uint8_t> out;
    std::uint32_t tanks = 0, healers = 0;
    for (std::uint8_t role : members)
    {
        tanks += role == kTank;
        healers += role == kHealer;
    }
    std::uint32_t const wantEach = size > 5 ? 2 : 1;
    std::uint32_t seats = size > members.size() ? size - std::uint32_t(members.size()) : 0;
    for (; tanks < wantEach && seats; ++tanks, --seats)
        out.push_back(kTank);
    for (; healers < wantEach && seats; ++healers, --seats)
        out.push_back(kHealer);
    out.insert(out.end(), seats, kDamage);
    return out;
}
}
