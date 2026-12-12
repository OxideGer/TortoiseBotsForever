#pragma once

#include <algorithm>
#include <cstdint>
#include <vector>

namespace TortoiseBots::self::raid
{
struct Duty
{
    std::uint64_t focus = 0;
    unsigned groups = 0;

    // A preferred tank or subgroup breaks close calls. Never outrank a critical patient with a routine top-up.
    int Bonus(std::uint64_t member, unsigned subgroup, int hp, bool pet) const
    {
        if (pet || hp > 90)
            return 0;
        if (focus && focus == member)
            return 36;
        return subgroup < 8 && (groups & (1u << subgroup)) ? 18 : 0;
    }
};

// Tanks are in priority order, with the marked main tank first. Keep a third
// of a normal raid and a sixth of a soak raid free for subgroup triage.
inline Duty Assign(std::vector<std::uint64_t> const& tanks, unsigned index, unsigned healers,
                   unsigned groups, bool raidGroup, bool soak)
{
    if (index >= healers)
        return {};
    std::vector<std::uint64_t> slots;
    if (!tanks.empty())
    {
        slots.push_back(tanks.front());
        if (raidGroup)
        {
            if (!soak)
                slots.push_back(tanks.front());
            for (int round = 0; round < (soak ? 3 : 1); ++round)
                slots.insert(slots.end(), tanks.begin() + 1, tanks.end());
            slots.push_back(tanks.front());
            if (!soak && tanks.size() > 1)
                slots.push_back(tanks[1]);
        }
    }
    unsigned assigned = std::min(unsigned(slots.size()), healers - healers / (soak ? 6u : 3u));
    if (index < assigned)
        return {slots[index], 0};
    unsigned const triage = healers - assigned;
    unsigned order = 0, mask = 0;
    for (unsigned group = 0; group < 8; ++group)
        if ((groups & (1u << group)) && order++ % triage == index - assigned)
            mask |= 1u << group;
    return {0, mask};
}

inline bool ThreatHold(float threat, float nextTank)
{
    return nextTank > 0 && threat >= nextTank * 0.9f;
}

// Original Molten Core add order, converted to the host's lower-number-first convention.
inline unsigned MoltenPriority(unsigned entry)
{
    switch (entry)
    {
        case 11668: return 1;
        case 12143: return 2;
        case 12265: return 3;
        case 11662: case 11663: return 4;
        case 12119: case 11661: case 11664: return 5;
        default: return 256;
    }
}

inline bool ShieldHold(unsigned entry, bool melee, bool caster, bool reflect, bool damageShield)
{
    return (entry == 11663 || entry == 11664) && ((caster && reflect) || (melee && damageShield));
}

inline bool MaySwitch(bool selected, bool targeting, bool engage, bool combat, bool tank, bool healer)
{
    return !selected && targeting && engage && combat && !tank && !healer;
}
}
