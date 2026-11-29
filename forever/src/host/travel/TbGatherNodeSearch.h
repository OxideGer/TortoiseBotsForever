#pragma once

// The gathering node search (issue #302). The gather need's probe runs it in the background (PurposeNeeded,
// host/TbHostTravelPurposes.cpp); the chooser's request for the two gather purposes (RequestTravelTargetAction::Execute)
// walks from that same collected result (GatherCandidates), so the need is never raised for a search the chooser answers
// differently, and no gather search ever runs on a bot's thread.

#include "playerbot/TravelMgr.h"
#include "playerbot/strategy/values/TravelValues.h"

#include <cstdint>
#include <vector>

class Player;

namespace tbhost
{
namespace travel
{

// What one background node search hands back.
struct GatherSearchResult
{
    ai::PartitionedTravelList found;                    // the nearest kGatherSpawnsPerEntry passing spawns of each node
    ai::TravelPointList nearest;                        // the collection's walk: the kGatherCollectPointBudget nearest of
                                                        // `found`, nearest first (prepared here, not on the bot's thread)
    std::vector<ai::WorldPosition const*> missingArea;  // spawns not judged for want of a kept area key (TbSpawnAreaKeys.h),
                                                        // the kGatherAreaMissMax nearest
};

// The node destinations (GetDestinations), the node rules once per node, then every spawn gated (the map, the window,
// the node's rules at that spawn and IsLocationLevelValid, both through the spawn's kept area key) and the nearest
// kGatherSpawnsPerEntry of each node kept, each under its own distance partition. Reads a snapshot, TravelMgr's static
// data and the kept area keys only, never the terrain: safe off the world thread.
GatherSearchResult GatherNodeSearch(ai::WorldPosition const& center, ai::PlayerTravelInfo const& info,
    uint32 purpose, float window);

// The probe's own collected candidates for this bot and purpose: what the chooser's gather request walks from, instead of
// a second search. Empty unless the gather need's answer is yes and its result still belongs to the bot's map, instance,
// session and position, and is young enough (TbGatherTripPlan.h ResultUsable). World thread (it reads the bot).
ai::PartitionedTravelList GatherCandidates(Player const* bot, uint32 purpose);

// The window both use: kGatherRequestWindowYd for a free bot without a real master, the old 10000 yd otherwise.
float GatherRequestWindow(bool masterless);

} // namespace travel
} // namespace tbhost
