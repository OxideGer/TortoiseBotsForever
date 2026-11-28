#pragma once

// The gathering node search (issue #302). The gather need's probe runs it in the background (PurposeNeeded,
// host/TbHostTravelPurposes.cpp); the chooser's request for the two gather purposes (RequestTravelTargetAction::Execute)
// walks from that same collected result (GatherCandidates), so the need is never raised for a search the chooser answers
// differently, and no gather search ever runs on a bot's thread.

#include "playerbot/TravelMgr.h"
#include "playerbot/strategy/values/TravelValues.h"

#include <cstdint>

class Player;

namespace tbhost
{
namespace travel
{

// The node destinations GetPartitions starts from (GetDestinations, onlyPossible), every spawn gated (the map, the window,
// IsLocationLevelValid) and the nearest kGatherSpawnsPerEntry of each node kept, each under its own distance partition.
// Reads a snapshot and TravelMgr's static data only: safe off the world thread.
ai::PartitionedTravelList GatherNodeSearch(ai::WorldPosition const& center, ai::PlayerTravelInfo const& info,
    uint32 purpose, float window);

// The probe's own collected candidates for this bot and purpose: what the chooser's gather request walks from, instead of
// a second search. Empty unless the gather need's answer is yes and its result still belongs to the bot's map, instance,
// session and position, and is young enough (TbGatherTripPlan.h ResultUsable). World thread (it reads the bot).
ai::PartitionedTravelList GatherCandidates(Player const* bot, uint32 purpose);

// The window both use: kGatherRequestWindowYd for a free bot without a real master, the old 10000 yd otherwise.
float GatherRequestWindow(bool masterless);

} // namespace travel
} // namespace tbhost
