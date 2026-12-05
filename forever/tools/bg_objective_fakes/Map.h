#pragma once

#include <cstdint>
#include <map>

#include "GameObject.h"

// Just enough of the core's map to answer the dropped-flag locator: the spawn-id index it scans, and a lookup by spawn id.
class Map
{
public:
    using GameObjectBySpawnIdContainer = std::map<std::uint32_t, GameObject*>;

    GameObject* GetGameObjectBySpawnId(std::uint32_t spawnId) const
    {
        auto const found = store.find(spawnId);
        return found == store.end() ? nullptr : found->second;
    }

    GameObjectBySpawnIdContainer& GetGameObjectBySpawnIdStore() { return store; }
    GameObjectBySpawnIdContainer const& GetGameObjectBySpawnIdStore() const { return store; }

    GameObjectBySpawnIdContainer store;
};
