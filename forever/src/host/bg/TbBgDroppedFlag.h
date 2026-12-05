// Where a dropped Warsong flag lies. The flag's world state only says "on the ground"; the live game object is the truth about
// where, and a knockback or a fall can put it tens of yards from where its carrier last stood. The carrier's last point is a
// hint for the one update a drop is first seen, never a cached answer.
#pragma once

#include <cstdint>

#include "host/bg/TbBgMapData.h"

#include "GameObject.h"
#include "Map.h"

namespace TortoiseBots
{
namespace bg
{

// The dropped flag of one side as this match last confirmed it. `spawnId` is the map's index of the live object; 0 means the
// point is the carrier's last position, which answers this update only.
struct DroppedFlagTrack
{
    bool known = false;
    float x = 0;
    float y = 0;
    float z = 0;
    std::uint32_t spawnId = 0;

    void Set(GameObject* flag, std::uint32_t id)
    {
        spawnId = id;
        x = flag->GetPositionX();
        y = flag->GetPositionY();
        z = flag->GetPositionZ();
        known = true;
    }

    void Clear()
    {
        known = false;
        spawnId = 0;
    }
};

// The live dropped flag of `entry` anywhere in the map, with its spawn id. The spawn-id store is the map's own index of every
// spawned object, so a flag knocked far from its carrier's last point is still found; a grid search around one bot only finds
// what stands near it.
inline GameObject* FindDroppedFlag(Map const* map, std::uint32_t entry, std::uint32_t* spawnId)
{
    if (!map)
        return nullptr;
    for (auto const& itr : map->GetGameObjectBySpawnIdStore())
        if (itr.second && itr.second->GetEntry() == entry)
        {
            if (spawnId)
                *spawnId = itr.first;
            return itr.second;
        }
    return nullptr;
}

// Confirms the tracked drop against the live object, or finds the object anywhere in the map and updates the track to where it
// really lies. When there is no object, the track is cleared, and only a drop first seen this update answers with the carrier's
// last point: the next update either confirms the object or keeps no point at all. True when a live object answered.
inline bool RefreshDroppedFlag(Map const* map, std::uint32_t entry, DroppedFlagTrack& track, bool dropJustSeen,
    BgPoint const& carrierPoint)
{
    GameObject* flag = track.spawnId == 0 ? nullptr : map->GetGameObjectBySpawnId(track.spawnId);
    if (flag && flag->GetEntry() != entry)
        flag = nullptr;
    std::uint32_t spawnId = flag ? track.spawnId : 0;
    if (!flag)
        flag = FindDroppedFlag(map, entry, &spawnId);
    if (flag)
    {
        track.Set(flag, spawnId);
        return true;
    }

    track.Clear();
    if (dropJustSeen)
    {
        track.known = true;
        track.x = carrierPoint.x;
        track.y = carrierPoint.y;
        track.z = carrierPoint.z;
    }
    return false;
}

} // namespace bg
} // namespace TortoiseBots
