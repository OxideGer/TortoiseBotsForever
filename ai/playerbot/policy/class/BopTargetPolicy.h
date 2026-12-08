#pragma once

#include <vector>

// Blessing of Protection target choice (#1082). The paladin never blesses the party's tank (the blessing stops the tank
// attacking and drops its threat), never a target under Forbearance, and only a target at or below the protect threshold
// (the same 30% the protect selector uses for a non-tank). Among the eligible allies the lowest health wins; the caster
// itself is a candidate only when it is not the tank.
namespace ai
{
struct BopCandidate
{
    bool isTank = false;        // the party's tank role (or the run's lead tank)
    bool forbearance = false;   // has Forbearance: a blessing would not land
    float healthPct = 100.0f;
    float distance = 0.0f;      // yards from the caster
};

const float kBopProtectHealthPct = 30.0f;
const float kBopRangeYd = 30.0f;

// Index of the chosen candidate, or -1 when no ally is eligible (then the action does not cast).
inline int PickBopTarget(std::vector<BopCandidate> const& candidates)
{
    int best = -1;
    for (int i = 0; i < static_cast<int>(candidates.size()); ++i)
    {
        BopCandidate const& c = candidates[i];
        if (c.isTank || c.forbearance)
            continue;
        if (c.healthPct > kBopProtectHealthPct || c.distance > kBopRangeYd)
            continue;
        if (best < 0 || c.healthPct < candidates[best].healthPct)
            best = i;   // strict "<": on a tie the earlier candidate stays
    }
    return best;
}
}
