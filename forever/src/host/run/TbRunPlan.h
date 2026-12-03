// The run a bot belongs to, as the bot's own AI reads it. Two small bridges,
// kept out of TbRun.h so an engine file does not pull the whole run record and
// the Turtle run policy into its build. Both work on the world thread's run
// tick boundary (the run table is only written there, while maps are idle).
#pragma once

#include <cstdint>

class Player;

namespace ai
{
struct DungeonPlan;
}

namespace TortoiseBots
{
namespace run
{
// The plan of the running or paused run this player leads or is bound to, or
// null when the player is not in a run. The plan pointer stays valid for the
// run's lifetime (a plan reload keeps a replaced table alive while a run holds
// one of its plans).
ai::DungeonPlan const* PlanOfMember(Player* member);

// One interrupt of a listed cast by a party bot: appended to its run's event
// ring as kind "interrupt" (`.tb run events`). Does nothing when the caster is
// not in a run.
void NoteInterrupt(Player* caster, std::uint32_t spellId, std::uint32_t targetEntry, int rank);
}
}
