// Which real players a bot-led run carries in its party. Plain data in, plain data out: no core type, so
// forever/tools/test_run_party_players.cpp runs it standalone.
//
// A bot-led run is for bots, with one exception: the player whose own binding leads the run (`.tb master` / `.bot commander bind`: the lead bot's
// commander is that real player). He may be in the party; the run never orders him and waits for him (the policy's PlayerHoldNote and
// RegroupPlayerWait). Nothing else changes that:
//   - the rule reads only the binding (the lead bot's commander) and the party (who each real member is, and where he is), never a name or a level;
//   - any other real player in the party is a stranger: a start refuses him and a running run pauses until he leaves (`player-in-group`), whether
//     he is in the world, between maps or logged out (his slot stays in the party until he leaves it);
//   - a run with no player commander (a server-owned crew, or a bot as commander) has no binding player: every real player is a stranger, as before;
//   - the binding player out of the world (a loading screen: an instance exit, a spirit release, a hearthstone; or logged out) cannot be waited for by
//     the policy (it reads only players in the world), so the run pauses with `player-away` naming him and goes on by itself the second he is back. A
//     logout is bounded by his binding: past the commander grace (TortoiseBots.Slice.MasterGraceSeconds, at most an hour) the binding ends, its bots
//     leave his party and the run ends ("the party no longer has this leader"). A start with him out of the world is refused with the same code.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace TortoiseBots
{
namespace run
{
namespace partyplayers
{
// The lead bot's commander (h3::CommanderGuid), as the rule needs it.
struct LeadCommander
{
    bool set = false;   // the lead bot has a commander
    bool bot = false;   // that commander is itself a bot (a bot-commanded crew is server-owned)
};

enum class Presence : uint8_t
{
    InWorld,        // in the world (alive, dead or a ghost: the policy's player rules take him from here)
    BetweenMaps,    // his character is loaded but out of the world: a loading screen
    LoggedOut,      // no character loaded: only his slot in the party is left
};

// One real (non-bot) member of the run's party.
struct RealMember
{
    std::string name;
    bool isCommander = false;   // his guid is the lead bot's commander
    Presence presence = Presence::InWorld;
};

// A player-bound run: the lead bot's commander is a real player. Nothing about where he is.
inline bool PlayerBound(LeadCommander const& commander)
{
    return commander.set && !commander.bot;
}

enum class Verdict : uint8_t
{
    Carried,    // the binding player in the world: the run goes on with him
    Away,       // the binding player out of the world: the run waits for him (pause player-away, resumes by itself)
    Stranger,   // anybody else: refused at the start, the run paused until he leaves (player-in-group)
};

inline Verdict Judge(LeadCommander const& commander, RealMember const& member)
{
    if (!PlayerBound(commander) || !member.isCommander)
        return Verdict::Stranger;
    return member.presence == Presence::InWorld ? Verdict::Carried : Verdict::Away;
}

// The party as a whole: the strongest verdict of its real members (a stranger before an away binding player; no real member, or only the carried
// binding player, is Carried) and the member it names.
struct PartyVerdict
{
    Verdict verdict = Verdict::Carried;
    RealMember member;          // the member the verdict names (empty name for Carried)
};

inline PartyVerdict JudgeParty(LeadCommander const& commander, std::vector<RealMember> const& realMembers)
{
    PartyVerdict out;
    for (RealMember const& member : realMembers)
    {
        Verdict const v = Judge(commander, member);
        if (v == Verdict::Stranger)
            return {v, member};
        if (v == Verdict::Away && out.verdict == Verdict::Carried)
            out = {v, member};
    }
    return out;
}

// The run waits for its party (the tick's join scan, SystemRun::DecideJoinStep's realPlayerInGroup).
inline bool Waits(PartyVerdict const& party)
{
    return party.verdict != Verdict::Carried;
}

// The pause and refusal code of a verdict that waits ("" for Carried).
inline char const* Code(Verdict verdict)
{
    switch (verdict)
    {
        case Verdict::Away: return "player-away";
        case Verdict::Stranger: return "player-in-group";
        case Verdict::Carried: return "";
    }
    return "";
}

inline char const* PresenceText(Presence presence)
{
    switch (presence)
    {
        case Presence::InWorld: return "in the world";
        case Presence::BetweenMaps: return "between maps (a loading screen)";
        case Presence::LoggedOut: return "logged out";
    }
    return "";
}

// Why the run waits, for the pause note, the status and a refused `.bot run resume` ("" for Carried). A server-owned run keeps its old words.
inline std::string WaitNote(LeadCommander const& commander, PartyVerdict const& party)
{
    std::string const& name = party.member.name;
    switch (party.verdict)
    {
        case Verdict::Carried:
            return std::string();
        case Verdict::Away:
            return "waiting for " + name + ": " + PresenceText(party.member.presence) +
                "; the run goes on by itself when he is back in the world (his binding, and the run with it, ends if he stays away past the commander grace)";
        case Verdict::Stranger:
            if (!PlayerBound(commander))
                return name + " is in the group: the run waits until the group is bots only again";
            return name + " is in the group and is not the player whose binding leads this run: the run waits until he leaves the group";
    }
    return std::string();
}

// Why a start is refused for one real member ("" when the start may carry him). A server-owned run keeps its old words.
inline std::string StartRefusal(LeadCommander const& commander, RealMember const& member)
{
    switch (Judge(commander, member))
    {
        case Verdict::Carried:
            return std::string();
        case Verdict::Away:
            return member.name + " is " + PresenceText(member.presence) + ": start the run once he is in the leader's instance";
        case Verdict::Stranger:
            if (!PlayerBound(commander))
                return member.name + " is not a host bot: a server-owned run is for bots only";
            return member.name + " is not the player whose binding leads this run: only that player may be in a bot-led run's party";
    }
    return std::string();
}
}
}
}
