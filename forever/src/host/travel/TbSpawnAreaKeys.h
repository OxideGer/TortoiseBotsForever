#pragma once

// A gather spawn's area, read from the terrain once and kept (review of 64145bd1f, high). The background node search
// never reads the terrain: the core frees unreferenced terrain grids on the world thread (TerrainMgr::Update, after the
// map threads have joined), so a read from a worker thread could use a grid being freed. A bot's own update runs on a
// map thread, which never overlaps that cleanup: the area key is read there, kept per spawn for the life of the server
// (spawns are static, owned by TravelMgr), and the worker judges a spawn only through its kept key
// (TbGatherTripPlan.h kGatherAreaMissMax and ReaskAfterAreaFill).

#include "playerbot/WorldPosition.h"

#include <cstdint>

namespace tbhost
{
namespace travel
{

// A copy of a spawn's position whose area is the kept key: GetArea, GetAreaLevel and the level/area rules built on them
// read no terrain through it.
class KeptAreaPosition : public ai::WorldPosition
{
public:
    KeptAreaPosition(ai::WorldPosition const& spawn, uint16_t areaKey) : ai::WorldPosition(spawn), _areaKey(areaKey) {}
    uint16 getAreaFlag() const override { return _areaKey; }

private:
    uint16_t _areaKey;
};

// The kept key of a spawn, if any. Any thread.
bool KeptAreaKey(ai::WorldPosition const* spawn, uint16_t& key);

// Reads the spawn's area from the terrain and keeps it. A bot's update thread only (a map thread), never a worker.
uint16_t KeepAreaKey(ai::WorldPosition const* spawn);

// The spawn with its kept area, reading and keeping it first when there is none. A bot's update thread only.
KeptAreaPosition SpawnWithKeptArea(ai::WorldPosition const* spawn);

} // namespace travel
} // namespace tbhost
