#pragma once

#include <string>
#include <vector>

// Warlock curse slot: `.bot choice curse` and the manual curse panel rows.
//   - a player's explicit order for one curse replaces whatever curse this
//     caster already has on the target (the core swaps its own aura), so the
//     order goes through even at the debuff cap: the count stays flat;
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

// At the debuff cap only a cast that replaces this caster's own curse gets
// through: the core swaps that aura in place, so the count does not grow.
inline bool WarlockCurseReplacesAtCap(bool playerOrdered, bool ownCurseOnTarget)
{
    return playerOrdered && ownCurseOnTarget;
}

}  // namespace TortoiseBots
