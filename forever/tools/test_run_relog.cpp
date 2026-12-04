// Standalone check of host/run/TbRunRelogPure.h (#815): a bot that logs out of a bot-led run's party keeps that leader through the logout and gets it
// back at its next login, once; a login that names a master, a grouped bot, an offline leader, a real player's party or a full party is left alone.
//   cd <worktree> && clang++ -std=c++20 -I forever/src forever/tools/test_run_relog.cpp -o /tmp/test_run_relog && /tmp/test_run_relog
#include "host/run/TbRunRelogPure.h"

#include <cstdio>
#include <string>

using TortoiseBots::run::relog::Decide;
using TortoiseBots::run::relog::Ledger;
using TortoiseBots::run::relog::Text;
using TortoiseBots::run::relog::Verdict;

namespace
{
int failures = 0;
int checks = 0;

void Check(bool ok, std::string const& what)
{
    ++checks;
    if (!ok)
    {
        ++failures;
        std::printf("FAIL: %s\n", what.c_str());
    }
}

// A guid stand-in: 0 is the empty guid, like ObjectGuid::Empty.
struct Guid
{
    unsigned value = 0;
    bool IsEmpty() const { return value == 0; }
    bool operator<(Guid const& other) const { return value < other.value; }
};

Guid G(unsigned value)
{
    Guid g;
    g.value = value;
    return g;
}
}

int main()
{
    constexpr unsigned kBot = 7, kOtherBot = 8, kLeader = 3;

    // 1. The binding survives the logout and maps back to the same leader at the next login, once.
    {
        Ledger<Guid> ledger;
        ledger.Note(G(kBot), G(kLeader));
        Check(ledger.Has(G(kBot)), "a logout with a run party leaves an entry");
        Check(ledger.Size() == 1, "one entry after one logout");
        Check(ledger.Take(G(kOtherBot)).IsEmpty(), "another bot's login takes nothing");
        Check(ledger.Take(G(kBot)).value == kLeader, "the bot's login maps back to the same leader");
        Check(ledger.Take(G(kBot)).IsEmpty(), "a second login finds nothing (one attempt per login)");
        Check(!ledger.Has(G(kBot)) && ledger.Size() == 0, "the consumed entry is gone");
    }

    // 2. A logout out of no run party (empty leader) drops an older entry and records nothing.
    {
        Ledger<Guid> ledger;
        ledger.Note(G(kBot), G(kLeader));
        ledger.Note(G(kBot), Guid());
        Check(!ledger.Has(G(kBot)), "a logout with no run party forgets the bot");
    }

    // 3. A later logout replaces the leader (the bot moved to another run party before it logged out).
    {
        Ledger<Guid> ledger;
        ledger.Note(G(kBot), G(kLeader));
        ledger.Note(G(kBot), G(5));
        Check(ledger.Take(G(kBot)).value == 5, "the newest run party is the one kept");
    }

    // 4. The login rule: every verdict, and the order of the checks.
    Check(Decide(false, false, false, true, true, true) == Verdict::None, "no entry: nothing to do");
    Check(Decide(true, false, false, true, true, true) == Verdict::Rejoin, "bot unbound, leader online, bot leader with room: rejoin");
    Check(Decide(true, true, false, true, true, true) == Verdict::AlreadyBound, "a login that named a master is never overridden");
    Check(Decide(true, true, false, false, false, false) == Verdict::AlreadyBound, "bound is checked before the leader");
    Check(Decide(true, false, true, true, true, true) == Verdict::AlreadyGrouped, "a bot already in a party is left alone");
    Check(Decide(true, false, true, false, false, false) == Verdict::AlreadyGrouped, "grouped is checked before the leader");
    Check(Decide(true, false, false, false, true, true) == Verdict::LeaderOffline, "an offline leader: the attempt is spent");
    Check(Decide(true, false, false, true, false, true) == Verdict::LeaderNotBot, "a real player's party is never touched");
    Check(Decide(true, false, false, true, true, false) == Verdict::PartyNoRoom, "a full party or a raid gets no bot");
    Check(Text(Verdict::Rejoin)[0] != '\0' && Text(Verdict::PartyNoRoom)[0] != '\0', "every verdict has a log word");

    std::printf("%d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
