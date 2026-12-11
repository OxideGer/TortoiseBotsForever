#pragma once

#include <string>
#include <vector>

// Warlock curse slot: `.bot choice curse` and the manual curse panel rows.
//   - a player's ordered curse replaces this caster's own curse in the same
//     slot (one Curse slot and one Bane slot per warlock), so the order goes
//     through even at the debuff cap: the swap keeps the count flat;
//   - an automatic pick leaves the running curse alone and stays capped.
// Pure functions of already-read facts, unit-tested on their own
// (tools/test_warlock_curse_slot_policy.cpp).

namespace TortoiseBots
{

// Panel rows that select this curse without a saved order; the merged
// Elements curse answers to the `curse shadow` alias too.
inline std::vector<std::string> WarlockCurseManualStrategies(std::string const& curseSpell)
{
    if (curseSpell == "curse of the elements")
        return { "curse elements", "curse shadow" };
    if (curseSpell == "curse of agony")
        return { "curse agony" };
    if (curseSpell == "curse of doom")
        return { "curse doom" };
    if (curseSpell == "curse of recklessness")
        return { "curse recklessness" };
    if (curseSpell == "curse of weakness")
        return { "curse weakness" };
    if (curseSpell == "curse of tongues")
        return { "curse tongues" };
    if (curseSpell == "curse of exhaustion")
        return { "curse exhaustion" };
    return {};
}

// Does the player's order (a saved word or the curse's manual row) select this
// exact cast? An automatic pick is no order and must not replace anything.
inline bool WarlockCurseIsPlayerOrdered(std::string const& orderedCurse, std::string const& castCurse, bool manualRow)
{
    if (castCurse.empty())
        return false;
    return orderedCurse == castCurse || manualRow;
}

// The core keeps one Curse slot and one Bane slot per warlock on a target
// (SpellInfo::IsAuraExclusiveBySpecificPerCasterWith): Agony and Doom are
// Banes there, every other curse is a Curse, and the two slots stand side by
// side.
inline bool WarlockCurseIsBane(std::string const& curseSpell)
{
    return curseSpell == "curse of agony" || curseSpell == "curse of doom";
}

// At the debuff cap only a cast that replaces this caster's own curse in the
// same slot gets through: the core swaps that aura, so the count does not
// grow. A cast into the other slot adds a debuff and stays capped.
inline bool WarlockCurseReplacesAtCap(bool playerOrdered, bool ownCurseInSameSlot)
{
    return playerOrdered && ownCurseInSameSlot;
}

}  // namespace TortoiseBots
