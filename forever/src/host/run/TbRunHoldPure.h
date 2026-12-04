// #846: the run's own holds never root a bot in a fight. PURE: only booleans in, one out, so forever/tools/test_run_hold_policy.cpp
// runs it without a server; the host reads the world (TbOrders.cpp MobsOnPartyMember) and lifts the hold.
#pragma once

namespace TortoiseBots
{
namespace run
{
// Lift the run's hold while the bot fights a live mob whose victim is a party member: the tank has to move and taunt, and the rest
// has to assist. Out of the fight the hold stands, and a hold that is not the run's (a `stay` a player gave the bot, never marked)
// is never lifted.
inline bool RunHoldLifted(bool runHold, bool inCombat, bool mobOnPartyMember)
{
    return runHold && inCombat && mobOnPartyMember;
}
}  // namespace run
}  // namespace TortoiseBots
