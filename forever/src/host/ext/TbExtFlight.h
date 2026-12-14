#pragma once
// The core side of the party flight (PlayerbotAI::UpdatePartyFlight) and of AiPlayerbot.BotInstantFlight.

#include "host/ext/TbExtFlightPure.h"

#include "DB2Stores.h"
#include "Player.h"

#include <vector>

// The whole route the player is flying; empty when it is not on a flight path.
inline std::vector<uint32> TaxiRouteOfPlayerCompat(Player const* player)
{
    if (!player || !player->IsInFlight())
        return {};
    return TortoiseBots::ext::flight::RouteToFollow(player->m_taxi.GetPath());
}

inline bool TaxiNodePositionCompat(uint32 node, uint32& mapId, float& x, float& y, float& z)
{
    TaxiNodesEntry const* const entry = sTaxiNodesStore.LookupEntry(node);
    if (!entry)
        return false;
    mapId = entry->ContinentID;
    x = entry->Pos.X;
    y = entry->Pos.Y;
    z = entry->Pos.Z;
    return true;
}

// The flight generator puts a player whose flight is ended early on the route's last node, as an arrival does.
inline bool TaxiInstantFinishCompat(Player* bot)
{
    if (!bot || !bot->IsInFlight())
        return false;
    bot->FinishTaxiFlight();
    return !bot->IsInFlight();
}
