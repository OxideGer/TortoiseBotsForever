#pragma once

#include <cstdint>
#include <map>

#include "GameObject.h"
#include "ObjectGuid.h"

// Just enough of the core's map to answer the dropped-flag locator: the spawn-id index it scans, and a lookup by guid.
class Map
{
public:
    using GameObjectBySpawnIdContainer = std::map<std::uint32_t, GameObject*>;

    GameObject* GetGameObject(ObjectGuid const& guid) const
    {
        for (auto const& itr : store)
            if (itr.second && itr.second->GetGUID().GetCounter() == guid.GetCounter())
                return itr.second;
        return nullptr;
    }

    GameObjectBySpawnIdContainer& GetGameObjectBySpawnIdStore() { return store; }
    GameObjectBySpawnIdContainer const& GetGameObjectBySpawnIdStore() const { return store; }

    GameObjectBySpawnIdContainer store;
};
