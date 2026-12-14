#pragma once
// Party flights: the route a bot books to fly after its player. Standard library only (forever/tools/test_ext_flight.cpp).

#include <cstdint>
#include <vector>

namespace TortoiseBots::ext::flight
{
// `path` is the player's own list of taxi nodes, the node of the running leg first. A bot books all of it, so a flight over
// several stops ends where the player's ends. Anything that is not a route (one node, a hole, a leg to itself) gives none.
template <class Path>
std::vector<std::uint32_t> RouteToFollow(Path const& path)
{
    std::vector<std::uint32_t> route;
    for (std::uint32_t const node : path)
    {
        if (!node || (!route.empty() && route.back() == node))
            return {};
        route.push_back(node);
    }
    if (route.size() < 2)
        route.clear();
    return route;
}

// Why the host must not put a bot next to its player now: the player is in the air, where a teleport drops the bot, or the
// bot flies itself and lands at the same place.
inline char const* CatchUpHeldByFlight(bool botInFlight, bool masterInFlight)
{
    if (botInFlight)
        return "in flight";
    return masterInFlight ? "commander in flight" : "";
}
}
