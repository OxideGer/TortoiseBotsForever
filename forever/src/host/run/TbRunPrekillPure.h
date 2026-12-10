// `.tb run prekill <leader> <plan> before <N>` (test setup) has two rules that are not about which rows it collects: a
// run going in the leader's instance owns those packs, and a creature a player outside the leader's party is fighting or
// has tapped is not the test setup's to kill. Both are plain facts in, a verdict out: no core type here, so
// tools/test_forever_plan_match.cpp compiles this header on its own.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace TortoiseBots
{
namespace run
{
namespace prekill
{
// One active run's leader where the instance guard reads it: the name the refusal shows, and the map instance he stands in.
struct RunSpot
{
    std::string leader;
    std::uint32_t mapId = 0;
    std::uint32_t instanceId = 0;
};

// The active run whose leader stands in this instance (null: none). An ended run owns nothing and is not passed in.
inline std::string const* ActiveRunInInstance(std::vector<RunSpot> const& runs, std::uint32_t mapId, std::uint32_t instanceId)
{
    for (RunSpot const& run : runs)
        if (run.mapId == mapId && run.instanceId == instanceId)
            return &run.leader;
    return nullptr;
}

// Whether a tapper or a fighter counts as "a player" whose creature the prekill leaves alone. A real player always counts; a
// host bot counts unless it is a member of the leader's party, the party the test setup kills for.
inline bool ClaimantIsPlayer(bool isHostBot, bool inLeaderParty)
{
    return !isHostBot || !inLeaderParty;
}
} // namespace prekill
} // namespace run
} // namespace TortoiseBots
