// #815: the rule for a bot that relogs between two dungeon runs. A bot-led run's party stays after the run ends; the bot's logout takes it out of
// that party (BotMgr::OnPlayerLogout), so at its next login the run finds it gone and the next `.tb run` refuses to start until it is re-added by
// hand. The ledger keeps the leader the bot was in a run party with, keyed by the bot's character guid, from the logout to the next login; the
// login puts the bot back into that leader's party (BotMgr::GroupWith) once, when the leader is a bot in the world and leads a party with room.
// Pure functions and a plain table, no game type (forever/tools/test_run_relog.cpp). The glue is TbRun.cpp (NoteRelogLeave, RestoreRelogOnLogin).
#pragma once

#include <cstddef>
#include <map>

namespace TortoiseBots
{
namespace run
{
namespace relog
{
// Bot guid -> the leader of the run party it logged out of. Guid is the character guid type (ObjectGuid in the module; any ordered key in a test).
// World thread only (plain data, no lock).
template <typename Guid>
class Ledger
{
public:
    // A logout: `leader` is the bot-led run party's leader, or empty when the bot was in no run party (the entry is then dropped, never kept).
    void Note(Guid const& bot, Guid const& leader)
    {
        if (leader.IsEmpty())
            entries_.erase(bot);
        else
            entries_[bot] = leader;
    }
    // A login: the leader the bot logged out of, empty when there is none. The entry is consumed, so one login is one attempt.
    Guid Take(Guid const& bot)
    {
        auto const it = entries_.find(bot);
        if (it == entries_.end())
            return Guid();
        Guid const leader = it->second;
        entries_.erase(it);
        return leader;
    }
    bool Has(Guid const& bot) const { return entries_.count(bot) != 0; }
    std::size_t Size() const { return entries_.size(); }

private:
    std::map<Guid, Guid> entries_;
};

enum class Verdict
{
    None,           // no logout entry: nothing to restore
    Rejoin,         // put the bot back into its leader's party
    AlreadyBound,   // the login already names a master (`.tb login <bot> <master>`, `.tb group`): that is the newer decision, never overridden
    AlreadyGrouped, // the bot is in a party already (the core kept it, or a login joined it): nothing to do
    LeaderOffline,  // the leader is not in the world: the attempt is spent, the bot stays out until it is grouped by hand
    LeaderNotBot,   // the leader is a real player: a real player's party is never touched
    PartyNoRoom     // the leader is not a party leader of a 5-man party with a free seat (a raid, a full party, or the leader lost the lead)
};

// `hasEntry`: the ledger had one for this login. The order of the checks is the order of the verdicts above.
inline Verdict Decide(bool hasEntry, bool botBound, bool botGrouped, bool leaderOnline, bool leaderIsBot, bool leaderLeadsRoomyParty)
{
    if (!hasEntry)
        return Verdict::None;
    if (botBound)
        return Verdict::AlreadyBound;
    if (botGrouped)
        return Verdict::AlreadyGrouped;
    if (!leaderOnline)
        return Verdict::LeaderOffline;
    if (!leaderIsBot)
        return Verdict::LeaderNotBot;
    if (!leaderLeadsRoomyParty)
        return Verdict::PartyNoRoom;
    return Verdict::Rejoin;
}

inline char const* Text(Verdict verdict)
{
    switch (verdict)
    {
        case Verdict::None: return "none";
        case Verdict::Rejoin: return "rejoin";
        case Verdict::AlreadyBound: return "already-bound";
        case Verdict::AlreadyGrouped: return "already-grouped";
        case Verdict::LeaderOffline: return "leader-offline";
        case Verdict::LeaderNotBot: return "leader-not-bot";
        case Verdict::PartyNoRoom: return "party-no-room";
    }
    return "none";
}
}
}
}
