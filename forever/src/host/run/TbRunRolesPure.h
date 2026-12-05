// The run start's role plan, with no game type (a pure function: forever/tools/test_run_roles_check.cpp). TbRun.cpp commits it at a start and
// reads the same list backwards at the run's end: one tank per run party, everyone else automatic and tank-capable demoted for the run only.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace TortoiseBots
{
namespace run
{
namespace roles
{
constexpr uint8_t kNone = 0, kTank = 1, kDps = 4;

// What the start read of one party member: `named` is the tank the command names, `stored` is its forced role (PlayerbotAIStorage), `canLeadRun`
// is whether its class may take the tank role at all, and `countsAsTank` is the AI's tank read of a member that is not the named one.
struct Member
{
    bool named = false;
    bool canLeadRun = false;
    uint8_t stored = kNone;
    bool countsAsTank = false;
};

// One role the start sets: the member's index in the input, the role it had and the role it is given.
struct Change
{
    size_t index = 0;
    uint8_t previous = kNone;
    uint8_t set = kNone;
};

// The start's role steps, in member order: the named tank first if it needs the tank role, then each other automatic tank -> dps.
inline std::vector<Change> PlanStartRoles(std::vector<Member> const& members)
{
    std::vector<Change> out;
    for (size_t i = 0; i < members.size(); ++i)
        if (members[i].named && members[i].stored != kTank && members[i].canLeadRun)
            out.push_back(Change{ i, members[i].stored, kTank });
    // A member with a stored role (tank or any other) chose it with `.tb role`: the start leaves it alone.
    for (size_t i = 0; i < members.size(); ++i)
        if (!members[i].named && members[i].stored == kNone && members[i].countsAsTank)
            out.push_back(Change{ i, kNone, kDps });
    return out;
}

// The restore of one change: true = put `previous` back; false = the stored role is no longer what the run set (someone changed it).
inline bool ShouldRestore(Change const& c, uint8_t storedNow) { return storedNow == c.set; }

// The role a temporary writer puts back when its hold ends (a run's end, a dungeon finder, group fill or bot LFG release:
// h3::RestoreBotRole and h3::SetBotRole): the role it names, and in place of "none" the bot's own lasting role (a hire's, `.bot role`,
// `.tb role`; PlayerbotAIStorage lasting role). A release never takes the owner's role away, and the role the bot plays is again
// the one its talents follow.
inline uint8_t RoleAfterTemporary(uint8_t requested, uint8_t lasting) { return requested != kNone ? requested : lasting; }

// A run's end for one change. `lastingAtStart` and `lastingNow` are the bot's own lasting role when the run set the change and now.
// The owner's role order during the run is their newest decision, even one that gives the very role the run set: the end writes it
// (true, `out` = lastingNow). Otherwise the old rule: a stored role someone changed during the run is left (false), and the run's
// own change goes back to the role it replaced, "none" read as the lasting role (RoleAfterTemporary).
inline bool RunEndRole(Change const& c, uint8_t storedNow, uint8_t lastingAtStart, uint8_t lastingNow, uint8_t& out)
{
    if (lastingNow != lastingAtStart)
    {
        out = lastingNow;
        return true;
    }
    if (!ShouldRestore(c, storedNow))
        return false;
    out = RoleAfterTemporary(c.previous, lastingNow);
    return true;
}
}
}
}
