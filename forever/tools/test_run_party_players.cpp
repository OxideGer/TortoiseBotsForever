// Standalone check of forever/src/host/run/TbRunPartyPlayersPure.h: which real players a bot-led run carries, at the start, second by second in the
// run's tick (the join scan of SystemRunPolicy.h, as TickRun drives it) and at a `.bot run resume`:
//   g++ -std=c++17 -O1 -Wall -Wextra -I. forever/tools/test_run_party_players.cpp -o /tmp/test_run_party_players && /tmp/test_run_party_players
#include "forever/src/host/run/TbRunPartyPlayersPure.h"
#include "runtime/SystemRunPolicy.h"

#include <cstdio>
#include <string>
#include <vector>

namespace pp = TortoiseBots::run::partyplayers;
namespace sr = TortoiseBots::SystemRun;

static int g_checks = 0, g_fail = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_fail; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

namespace
{
pp::LeadCommander const kPlayerBound{true, false};      // `.tb master` / `.bot commander bind` by a real player
pp::LeadCommander const kServerOwned{false, false};     // no commander
pp::LeadCommander const kBotCommanded{true, true};      // a bot commands the lead bot

pp::RealMember Binder(pp::Presence presence = pp::Presence::InWorld) { return {"Celena", true, presence}; }
pp::RealMember Stranger(pp::Presence presence = pp::Presence::InWorld) { return {"Nox", false, presence}; }

// The run as TickRun's join block and ResumeRun see it (TbRun.cpp): state, the join flag, the pause note and code.
struct SimRun
{
    bool running = true;
    bool pausedForPlayer = false;
    std::string note;
    std::string code;
    int pauses = 0;
    int resumes = 0;
};

// One tick of TickRun's join block, line for line: JudgeRunParty, JoinFlagAfterScan, DecideJoinStep, the note kept current while paused.
void Tick(SimRun& run, pp::LeadCommander const& commander, std::vector<pp::RealMember> const& realMembers)
{
    bool const realPlayer = !realMembers.empty();
    pp::PartyVerdict const party = realPlayer ? pp::JudgeParty(commander, realMembers) : pp::PartyVerdict();
    bool const pauseForPlayer = pp::Waits(party);
    run.pausedForPlayer = sr::JoinFlagAfterScan(run.running, pauseForPlayer, run.pausedForPlayer);
    std::string const waitNote = !pauseForPlayer ? std::string()
        : pp::PlayerBound(commander) ? pp::WaitNote(commander, party) : std::string(sr::kPlayerJoinedNote);
    switch (sr::DecideJoinStep(run.running, !run.running, run.pausedForPlayer, pauseForPlayer))
    {
        case sr::JoinStep::Pause:
            run.running = false;
            run.note = waitNote;
            run.pausedForPlayer = true;
            run.code = pp::Code(party.verdict);
            ++run.pauses;
            break;
        case sr::JoinStep::Resume:
            run.pausedForPlayer = false;
            run.running = true;
            run.note.clear();
            run.code.clear();
            ++run.resumes;
            break;
        case sr::JoinStep::None:
            if (!run.running && run.pausedForPlayer && pauseForPlayer)
                run.note = waitNote;
            break;
    }
}

// ResumeRun's party check: "" = the resume goes ahead, else the refusal's code (its detail is WaitNote, never empty).
std::string ResumeRefusal(pp::LeadCommander const& commander, std::vector<pp::RealMember> const& realMembers)
{
    pp::PartyVerdict const party = pp::JudgeParty(commander, realMembers);
    if (!pp::Waits(party))
        return std::string();
    CHECK(!pp::WaitNote(commander, party).empty());
    return pp::Code(party.verdict);
}

bool Has(std::string const& text, char const* part) { return text.find(part) != std::string::npos; }
}

static void TestJudge()
{
    // (a) the real party member who IS the binding player is carried.
    CHECK(pp::Judge(kPlayerBound, Binder()) == pp::Verdict::Carried);
    CHECK(pp::StartRefusal(kPlayerBound, Binder()).empty());
    // Out of the world the binding player is still his binding's player: the run waits for him, never treats him as a stranger.
    CHECK(pp::Judge(kPlayerBound, Binder(pp::Presence::BetweenMaps)) == pp::Verdict::Away);
    CHECK(pp::Judge(kPlayerBound, Binder(pp::Presence::LoggedOut)) == pp::Verdict::Away);
    // (b) any other real player is a stranger, wherever he is.
    for (pp::Presence presence : {pp::Presence::InWorld, pp::Presence::BetweenMaps, pp::Presence::LoggedOut})
    {
        CHECK(pp::Judge(kPlayerBound, Stranger(presence)) == pp::Verdict::Stranger);
        CHECK(pp::Judge(kServerOwned, Stranger(presence)) == pp::Verdict::Stranger);
        CHECK(pp::Judge(kBotCommanded, Stranger(presence)) == pp::Verdict::Stranger);
    }
    // A run with no player commander has no binding player: a member marked as the commander (a bot commander's guid cannot be a real member, and
    // with none set nobody is) is still a stranger.
    CHECK(pp::Judge(kServerOwned, Binder()) == pp::Verdict::Stranger);
    CHECK(pp::Judge(kBotCommanded, Binder()) == pp::Verdict::Stranger);

    // The start: the stranger and the away binding player are refused with a code and a reason.
    CHECK(std::string(pp::Code(pp::Judge(kPlayerBound, Stranger()))) == "player-in-group");
    CHECK(Has(pp::StartRefusal(kPlayerBound, Stranger()), "Nox is not the player whose binding leads this run"));
    CHECK(std::string(pp::Code(pp::Judge(kPlayerBound, Binder(pp::Presence::BetweenMaps)))) == "player-away");
    CHECK(Has(pp::StartRefusal(kPlayerBound, Binder(pp::Presence::BetweenMaps)), "Celena is between maps"));
    CHECK(Has(pp::StartRefusal(kPlayerBound, Binder(pp::Presence::LoggedOut)), "Celena is logged out"));
    // A server-owned run keeps its old refusal word for word.
    CHECK(pp::StartRefusal(kServerOwned, Stranger()) == "Nox is not a host bot: a server-owned run is for bots only");

    // The party: a stranger outranks an away binding player, an away binding player outranks a carried one.
    pp::PartyVerdict v = pp::JudgeParty(kPlayerBound, {Binder(), Stranger()});
    CHECK(v.verdict == pp::Verdict::Stranger && v.member.name == "Nox");
    v = pp::JudgeParty(kPlayerBound, {Binder(pp::Presence::LoggedOut), Stranger(pp::Presence::LoggedOut)});
    CHECK(v.verdict == pp::Verdict::Stranger && v.member.name == "Nox");
    v = pp::JudgeParty(kPlayerBound, {Binder(pp::Presence::BetweenMaps)});
    CHECK(v.verdict == pp::Verdict::Away && v.member.name == "Celena");
    CHECK(!pp::Waits(pp::JudgeParty(kPlayerBound, {Binder()})));
    // (c) no real member at all: nothing waits, whoever commands.
    CHECK(!pp::Waits(pp::JudgeParty(kPlayerBound, {})));
    CHECK(!pp::Waits(pp::JudgeParty(kServerOwned, {})));
    CHECK(!pp::Waits(pp::JudgeParty(kBotCommanded, {})));
}

static void TestTick()
{
    // (c) an all-bot run is unchanged: no pause, no note, nothing to refuse at a resume, for an hour of ticks.
    for (pp::LeadCommander const& commander : {kServerOwned, kBotCommanded, kPlayerBound})
    {
        SimRun run;
        for (int i = 0; i < 3600; ++i)
            Tick(run, commander, {});
        CHECK(run.running && run.pauses == 0 && run.note.empty() && !run.pausedForPlayer);
        CHECK(ResumeRefusal(commander, {}).empty());
    }

    // (a) the binding player in the party: the run goes on.
    {
        SimRun run;
        for (int i = 0; i < 600; ++i)
            Tick(run, kPlayerBound, {Binder()});
        CHECK(run.running && run.pauses == 0);
        CHECK(ResumeRefusal(kPlayerBound, {Binder()}).empty());
    }

    // (b) a stranger invited to a player-bound run's party: paused with a reason that names him, a resume is refused with it, and the run goes on
    // by itself once he leaves.
    {
        SimRun run;
        Tick(run, kPlayerBound, {Binder()});
        Tick(run, kPlayerBound, {Binder(), Stranger()});
        CHECK(!run.running && run.pauses == 1 && run.code == "player-in-group");
        CHECK(Has(run.note, "Nox is in the group and is not the player whose binding leads this run"));
        CHECK(ResumeRefusal(kPlayerBound, {Binder(), Stranger()}) == "player-in-group");
        for (int i = 0; i < 60; ++i)
            Tick(run, kPlayerBound, {Binder(), Stranger()});
        CHECK(!run.running && run.pauses == 1);
        Tick(run, kPlayerBound, {Binder()});
        CHECK(run.running && run.resumes == 1 && !run.pausedForPlayer);
    }
    // ... a stranger between maps or logged out still holds his slot: the same pause.
    for (pp::Presence presence : {pp::Presence::BetweenMaps, pp::Presence::LoggedOut})
    {
        SimRun run;
        Tick(run, kPlayerBound, {Binder(), Stranger(presence)});
        CHECK(!run.running && run.code == "player-in-group" && Has(run.note, "Nox"));
        CHECK(ResumeRefusal(kPlayerBound, {Binder(), Stranger(presence)}) == "player-in-group");
    }
    // ... and a server-owned run keeps its old pause, note word for word.
    {
        SimRun run;
        Tick(run, kServerOwned, {Stranger()});
        CHECK(!run.running && run.code == "player-in-group" && run.note == sr::kPlayerJoinedNote);
        for (int i = 0; i < 60; ++i)
            Tick(run, kServerOwned, {Stranger()});
        CHECK(run.note == sr::kPlayerJoinedNote);
        Tick(run, kServerOwned, {});
        CHECK(run.running && run.resumes == 1);
    }

    // Between maps (an instance exit, a spirit release, a hearthstone): the binding player is not a stranger. The run waits for him with
    // player-away, names why, refuses a manual resume with that reason, and goes on by itself the second he is back in the world.
    {
        SimRun run;
        Tick(run, kPlayerBound, {Binder()});
        Tick(run, kPlayerBound, {Binder(pp::Presence::BetweenMaps)});
        CHECK(!run.running && run.code == "player-away");
        CHECK(Has(run.note, "waiting for Celena: between maps") && Has(run.note, "goes on by itself"));
        CHECK(ResumeRefusal(kPlayerBound, {Binder(pp::Presence::BetweenMaps)}) == "player-away");
        for (int i = 0; i < 20; ++i)
            Tick(run, kPlayerBound, {Binder(pp::Presence::BetweenMaps)});
        Tick(run, kPlayerBound, {Binder()});
        CHECK(run.running && run.resumes == 1 && !run.pausedForPlayer && run.pauses == 1);
    }

    // A logout mid-run: the same wait, never a silent refusal and never a pause that outlives him. He logs back in: the run goes on by itself.
    {
        SimRun run;
        Tick(run, kPlayerBound, {Binder()});
        Tick(run, kPlayerBound, {Binder(pp::Presence::LoggedOut)});
        CHECK(!run.running && run.code == "player-away" && Has(run.note, "Celena: logged out") && Has(run.note, "commander grace"));
        CHECK(ResumeRefusal(kPlayerBound, {Binder(pp::Presence::LoggedOut)}) == "player-away");
        for (int i = 0; i < 300; ++i)
            Tick(run, kPlayerBound, {Binder(pp::Presence::LoggedOut)});
        Tick(run, kPlayerBound, {Binder(pp::Presence::BetweenMaps)});     // the login's loading screen
        CHECK(!run.running && run.code == "player-away" && Has(run.note, "between maps"));
        Tick(run, kPlayerBound, {Binder()});
        CHECK(run.running && run.resumes == 1);
    }
    // ... he stays away past the commander grace: his binding ends (the lead bot has no commander any more). He is in no binding then, so his slot
    // is a stranger's: the run stays paused with a reason (the release's bots-leave then ends the run in TickRun), and if he left the group too the
    // run goes on by itself.
    {
        SimRun run;
        Tick(run, kPlayerBound, {Binder(pp::Presence::LoggedOut)});
        CHECK(!run.running && run.code == "player-away");
        Tick(run, kServerOwned, {Stranger(pp::Presence::LoggedOut)});
        CHECK(!run.running && run.note == sr::kPlayerJoinedNote);
        CHECK(ResumeRefusal(kServerOwned, {Stranger(pp::Presence::LoggedOut)}) == "player-in-group");
        Tick(run, kServerOwned, {});
        CHECK(run.running && run.resumes == 1);
    }

    // The note follows the cause while the pause lasts (the pause event keeps the code it was taken with; a resume is refused with the current one): the binding player away, then back while a stranger is in; then the stranger leaves.
    {
        SimRun run;
        Tick(run, kPlayerBound, {Binder(pp::Presence::BetweenMaps)});
        CHECK(run.code == "player-away");
        Tick(run, kPlayerBound, {Binder(), Stranger()});
        CHECK(!run.running && Has(run.note, "Nox") && ResumeRefusal(kPlayerBound, {Binder(), Stranger()}) == "player-in-group");
        Tick(run, kPlayerBound, {Binder(pp::Presence::LoggedOut), Stranger()});
        CHECK(Has(run.note, "Nox") && ResumeRefusal(kPlayerBound, {Binder(pp::Presence::LoggedOut), Stranger()}) == "player-in-group");
        Tick(run, kPlayerBound, {Binder(pp::Presence::LoggedOut)});
        CHECK(!run.running && Has(run.note, "waiting for Celena: logged out") && ResumeRefusal(kPlayerBound, {Binder(pp::Presence::LoggedOut)}) == "player-away");
        Tick(run, kPlayerBound, {Binder()});
        CHECK(run.running && run.resumes == 1 && run.pauses == 1);
    }

    // A run paused for something else (a GM pause, a hold) is never resumed by the join scan, whoever is in the party.
    {
        SimRun run;
        run.running = false;
        run.note = "paused by Celena";
        Tick(run, kPlayerBound, {Binder()});
        Tick(run, kPlayerBound, {});
        CHECK(!run.running && run.resumes == 0 && run.note == "paused by Celena");
    }
}

int main()
{
    TestJudge();
    TestTick();
    std::printf("%s checks=%d failures=%d\n", g_fail ? "RESULT: FAIL" : "RESULT: PASS", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
