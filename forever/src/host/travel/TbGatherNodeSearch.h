#pragma once

// The gathering node search (issue #302), ONE function for both askers, as ClassTrainerSearch is for the trainer: the
// gather need's probe (PurposeNeeded, host/TbHostTravelPurposes.cpp) and the chooser's request for the two gather
// purposes (RequestTravelTargetAction::Execute). Same partitions, window, onlyPossible and area rule, so the need can never
// be raised for a search the chooser then answers empty.

#include "playerbot/TravelMgr.h"
#include "playerbot/strategy/values/TravelValues.h"

namespace tbhost
{
namespace travel
{

// sTravelMgr.GetPartitions(center, the chooser's travelPartitions, info, purpose, {}, onlyPossible=true, window).
// Safe off the world thread (the chooser runs it in its std::async).
ai::PartitionedTravelList GatherNodeSearch(ai::WorldPosition const& center, ai::PlayerTravelInfo const& info,
    uint32 purpose, float window);

// The window both use: kGatherRequestWindowYd for a free bot without a real master, the old 10000 yd otherwise.
float GatherRequestWindow(bool masterless);

} // namespace travel
} // namespace tbhost
