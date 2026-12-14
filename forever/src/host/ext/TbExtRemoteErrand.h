// What the upstream host asks of a shopping trip (`remote <bot> errand ...`, TbExtRemoteErrand.cpp). host/TbHostDowntime.cpp calls it, so
// the seams of the downtime window (engine pause, no catch-up teleport, an accepted order ends it) hold for the trip as well.
// World thread only.
#pragma once

#include "ObjectGuid.h"

class Player;

namespace TortoiseBots::ext::errand
{
bool IsOut(ObjectGuid const& bot);
// An accepted owner order takes the bot: the trip ends where it stands. A no-op without a trip.
void EndForOrder(Player* bot);
}
