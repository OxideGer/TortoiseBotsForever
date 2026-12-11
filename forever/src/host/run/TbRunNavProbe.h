// #1248: the host's own navmesh question for the floor-fall teleport: is there ANY route between the polygons under a member
// and under the lead bot? The core's PathGenerator cannot answer it (its INCOMPLETE and NOPATH results do not say whether the
// search ran dry or stopped at a limit, and the text it keeps for an incomplete corridor is the same for both), so this asks
// Detour directly and names every way the answer can fall short (facts::NavProbe). The decision on top of it is pure:
// facts::ClassifyMemberWay (TbRunFactsPure.h, table-tested by tools/test_dungeon_run_policy.cpp) and
// DungeonRun::FellTeleportAuthorized.
#pragma once

#include "host/run/TbRunFactsPure.h"

#include <cstdint>

namespace TortoiseBots
{
namespace run
{
namespace navprobe
{
// The answer for the map instance's mesh, member at (ax,ay,az) and lead bot at (bx,by,bz), both in world coordinates:
//  * NotRun: no mesh for the map, or the query could not be set up;
//  * TileMissing: a navmesh tile at either end is not loaded (the mesh says nothing there);
//  * MemberOffMesh: the member's tile is loaded and no polygon lies within the walkable box around it (3 yd across, 5 yd
//    up and down, the core's own first picking box), while the lead bot stands on one;
//  * LeadOffMesh: the lead bot stands on no polygon (nothing to route to);
//  * RouteExists: some polygon under the member is connected to some polygon under the lead bot;
//  * Limit: no route was found, but the answer is not a proof: an endpoint polygon was dropped (query overflow, the candidate
//    cap), a connected piece of the mesh is over the flood's cap, or the piece reaches a tile-border edge whose neighbour tile
//    is not loaded (or an off-mesh connection with an unlinked end), so the loaded mesh may simply be missing the route;
//  * Failed: a Detour call failed or took invalid input;
//  * Exhausted: the whole connected piece of the mesh under every member candidate was visited (flags ignored), every border
//    edge of it was covered by a loaded tile, every polygon under both ends was a candidate, and none of it holds a polygon
//    under the lead bot: no route connects them.
facts::NavProbe ProbeRoute(std::uint32_t mapId, std::uint32_t instanceId, float ax, float ay, float az, float bx, float by,
    float bz);
} // namespace navprobe
} // namespace run
} // namespace TortoiseBots
