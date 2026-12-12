#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace TortoiseBots::worldboss
{
enum class Role { Tank, Heal, Damage };

struct Candidate
{
    std::size_t index;
    float distance;
    Role role;
};

// Keep the nearest tank at the front, then reserve one healer per five seats.
inline std::vector<Candidate> Draft(std::vector<Candidate> candidates, unsigned minimum, unsigned maximum)
{
    if (candidates.size() < minimum || minimum < 2 || maximum < minimum)
        return {};
    std::stable_sort(candidates.begin(), candidates.end(), [](Candidate a, Candidate b) { return a.distance < b.distance; });
    std::vector<Candidate> chosen;
    auto take = [&](Role role)
    {
        auto it = std::find_if(candidates.begin(), candidates.end(), [role](Candidate c) { return c.role == role; });
        if (it == candidates.end())
            return false;
        chosen.push_back(*it);
        candidates.erase(it);
        return true;
    };
    unsigned const seats = std::min<unsigned>(maximum, unsigned(candidates.size()));
    if (!take(Role::Tank) || !take(Role::Heal))
        return {};
    for (unsigned i = 1; i < (seats + 4) / 5 && take(Role::Heal); ++i) { }
    chosen.insert(chosen.end(), candidates.begin(), candidates.begin() + (seats - chosen.size()));
    return chosen;
}

enum class Step { Gather, Pull, Fight, Release };

struct Progress
{
    std::uint64_t started = 0;
    std::uint64_t pull = 0;
    std::uint64_t lastCombat = 0;
};

inline Step Advance(Progress& state, std::uint64_t now, unsigned timeout, unsigned minimum,
                    unsigned living, unsigned assembled, bool tankReady, bool healerReady, bool combat)
{
    if (now - state.started >= timeout || !living)
        return Step::Release;
    if (!state.pull)
    {
        if (living < minimum || now - state.started >= 600)
            return Step::Release;
        if (assembled < minimum || !tankReady || !healerReady)
            return Step::Gather;
        state.pull = now;
        state.lastCombat = now;
    }
    if (combat)
        state.lastCombat = now;
    if (now - state.lastCombat >= 30)
        return Step::Release;
    return now - state.pull < 3 ? Step::Pull : Step::Fight;
}
}
