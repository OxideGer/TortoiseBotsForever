// One limit for hired companions and own characters together. Core-free: forever/tools/test_ext_limit.cpp runs it standalone.
#pragma once

#include <algorithm>
#include <cstdint>

namespace TortoiseBots::ext::limit
{
// How many of one kind a player may have: the kind's own limit, and what the other kind leaves of the shared one (0 = none).
inline std::uint32_t Room(std::uint32_t ownLimit, std::uint32_t shared, std::uint32_t otherKind)
{
    return shared ? std::min(ownLimit, shared - std::min(shared, otherKind)) : ownLimit;
}
}
