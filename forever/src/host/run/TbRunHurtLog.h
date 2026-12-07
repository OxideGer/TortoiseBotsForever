// The hurt log's only production entry: the unit script notes each hit on a party member from a map thread
// (host/TbHostBehaviourFeed.cpp) while the run's engaged read asks on the world thread (TbRunFacts.cpp), so both go through one
// mutex here. The rules stay pure and single-threaded in TbRunFactsPure.h (HurtLog).
#pragma once

#include <cstdint>

namespace TortoiseBots
{
namespace run
{
namespace hurtlog
{

void Note(std::uint64_t attacker, std::uint32_t nowMs);
bool Within(std::uint64_t attacker, std::uint32_t nowMs);

} // namespace hurtlog
} // namespace run
} // namespace TortoiseBots
