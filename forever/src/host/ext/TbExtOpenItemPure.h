#pragma once
// When a bot opens a container from its bags. Standard library only (forever/tools/test_ext_flight.cpp).

#include <cstdint>

namespace TortoiseBots::ext::openitem
{
struct Facts
{
    bool owned = false;
    bool hasLoot = false;
    bool locked = false;
    bool wrapped = false;   // a gift: unwrapping is an asynchronous read in the core, not a loot window
    bool alive = false;
    bool trading = false;   // the container may lie in the trade window
    std::uint32_t freeSlots = 0;
};

inline bool MayOpen(Facts const& facts)
{
    return facts.owned && facts.hasLoot && !facts.locked && !facts.wrapped && facts.alive && !facts.trading && facts.freeSlots > 0;
}
}
