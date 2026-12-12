#pragma once

#include "Group.h"
#include "Map.h"
#include "ObjectAccessor.h"
#include "Player.h"

#include <algorithm>

namespace TortoiseBots
{
inline uint32 InstanceSeats(Player* player)
{
    InstanceMap* instance = player && player->GetMap() ? player->GetMap()->ToInstanceMap() : nullptr;
    if (!instance)
        return 40;
    uint32 const capacity = instance->GetPlayerCapacity();
    return capacity ? std::min(40u, capacity) : 40u;
}

inline uint32 PartyInstanceSeats(Group* group, Player* joining)
{
    uint32 seats = InstanceSeats(joining);
    if (group)
        for (Group::MemberSlot const& slot : group->GetMemberSlots())
            seats = std::min(seats, InstanceSeats(ObjectAccessor::FindConnectedPlayer(slot.guid)));
    return seats;
}
}
