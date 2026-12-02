// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) Karrz (Karrz1). From WoW Forever Bots (Karrz1/Karrz-playerbots-wow-forever,
// src/modules/PlayerbotV2/Api/PartialRouteStall.h, e06b9e2), GPL-2.0-or-later; used in this AGPL-3.0 module under the "or later" grant.

// Stops a bot from walking partial routes toward a far goal forever without getting closer. A route past the path cap comes back as a
// partial ending at the reachable polygon nearest the goal. From one pose that end can lie down a ramp, from the next one back up it, so
// every partial is "reachable" and the bot walks between two local minima. Judged on net progress, not on the shape of a single partial:
// every driven partial counts, and only genuinely closing in on the goal gives the budget back. The run leader turns the answer into its
// pause event (`stall:partial`).
//
// Pure rule on plain values, no core include: forever/tools/test_karrz_stall_guards.cpp runs it standalone.

#pragma once

#include <cstdint>

namespace ai
{
namespace stall
{

struct PartialRouteStall
{
    std::uint64_t goalKey = 0;
    float bestDist = 1e9f;          // closest the bot has been to the goal since the budget was last refilled
    std::uint32_t stalled = 0;      // partials driven since then without closing in
};

constexpr float kPartialRouteMinGainYd = 5.0f;          // closing in by less than this is not progress
constexpr std::uint32_t kPartialRouteMaxPartials = 8u;  // a pocket needs a few legs to climb out of; a loop never closes in

// Call before driving a partial route. `distToGoal` is the bot's current distance to the goal.
// Returns true when the partial may be driven, false when the bot has walked the budget without getting closer.
inline bool AllowPartialRoute(PartialRouteStall& st, std::uint64_t goalKey, float distToGoal)
{
    if (st.goalKey != goalKey || distToGoal + kPartialRouteMinGainYd < st.bestDist)
    {
        st.goalKey = goalKey;
        st.bestDist = distToGoal;
        st.stalled = 0;
        return true;
    }
    if (distToGoal < st.bestDist)
        st.bestDist = distToGoal;
    ++st.stalled;
    return st.stalled <= kPartialRouteMaxPartials;
}

// Whether a partial that ends no closer to the goal is a long route cut by the path cap (walk it) rather than a goal off the navmesh
// (refuse it). The path finder's partial for a goal it cannot reach ends at the searched polygon nearest the goal, never meaningfully
// farther than the start; one that ends well farther away is the first stretch of a real route that winds away first. A far goal (more
// than kPartialRouteFarGoalYd) was always walked this way. A near one that winds was refused forever: the tank on the ledge 18 yd above
// Oggleflint (27 yd away) got a 72-point partial back down into the pit 99 yd from it on every try and stood there for good.
constexpr float kPartialRouteFarGoalYd = 100.0f;
constexpr float kPartialRouteSlackYd = 10.0f;   // a partial ending this much farther than the start was cut, not refused

constexpr bool PartialIsTruncatedRoute(float curToDst, float endToDst)
{
    return curToDst > kPartialRouteFarGoalYd || endToDst > curToDst + kPartialRouteSlackYd;
}

} // namespace stall
} // namespace ai
