// Standalone check for TBF #1013 (runtime/DungeonRunPolicy.h ResumeLiveGateTick; forever/src/host/run/TbRunFactsPure.h):
//   g++ -std=c++17 -I. -Wall -Wextra tools/test_run_resume_live_gate_policy.cpp -o /tmp/test_resume_gate && /tmp/test_resume_gate
// Live Stratholme (strat-live-first-1457): each `tb run resume` regrouped the party inside the live Crimson camp and they died within 3-30 s,
// and the wipe return's read of the point missed a Gallant and a Conjuror 10.4 and 12.8 yd off it.
//   1. After a resume (and a landed wipe return) the first move reads its point and pauses, naming the point, when a live unit holds it
//      (the wipe return's rule: its own aggro reach plus kLiveHostileMarginYd), however far the lead stands from the point.
//   2. A clear point walks; only that first move is gated; AiPlayerbot.DungeonRunResumeLiveGate = 0 is the old walk.
//   3. The glue's rescue read: a scan over an unloaded grid is no read, and a creature running home in evade mode counts at its home.
#include "../runtime/DungeonRunPolicy.h"
#include "../forever/src/host/run/TbRunFactsPure.h"

#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

#define CHECK(x) do { \
    if (!(x)) { \
        std::cerr << "Assertion failed at line " << __LINE__ << ": " #x "\n"; \
        std::exit(1); \
    } \
} while (0)

using namespace TortoiseBots::DungeonRun;
using ai::DungeonPlan;
using ai::PlanStep;
using ai::PlanStepKind;
namespace fx = TortoiseBots::run::facts;

static PlanStep MoveAt(float x, float y = 0.0f)
{
    PlanStep s;
    s.kind = PlanStepKind::Move;
    s.x = x;
    s.y = y;
    ai::NormalizePlanStep(s);
    return s;
}

static PlanStep PullAt(float x, std::uint32_t entry)
{
    PlanStep s;
    s.kind = PlanStepKind::Pull;
    s.x = x;
    s.radius = 7.0f;
    s.entries = {entry};
    ai::NormalizePlanStep(s);
    return s;
}

// The lead stands at x 0, the point of step `idx` is far off (not in sight): the read around the point is the only thing that can see a pack.
static Facts Far()
{
    Facts f;
    f.total = 5;
    f.alive = 5;
    f.carrier = "Tank";
    f.seen = false;
    f.resumeLiveGate = true;
    return f;
}

static void ReadFor(Facts& f, const PlanStep& p, std::vector<float> unitsYd, float reachYd = 20.0f)
{
    f.rescueRead = true;
    f.rescueReadX = p.x;
    f.rescueReadY = p.y;
    f.rescueReadZ = p.z;
    f.rescueReach.clear();
    std::uint32_t guid = 100;
    for (float const yd : unitsYd)
    {
        StandPackReach u;
        u.guid = guid++;
        u.entry = 10424;
        u.x = p.x + yd;
        u.y = p.y;
        u.z = p.z;
        u.reachYd = reachYd;
        f.rescueReach.push_back(u);
    }
}

// A paused run at step 1 (a move 200 yd out), resumed: the first ticks are the regroup, then the move.
static Run PausedAtMove(DungeonPlan& plan)
{
    plan.steps = {MoveAt(10.0f), MoveAt(200.0f), MoveAt(260.0f), PullAt(320.0f, 10419)};
    Run r = Start(&plan, 1);
    r.state = State::Paused;
    return r;
}

// The gate's own pauses (the walk that follows may stop for other reasons: these tests give it no navmesh).
static bool GatePause(Run const& r)
{
    return r.state == State::Paused &&
        (r.note.find("live pack") != std::string::npos || r.note.find("could not be read") != std::string::npos);
}

// Ticks with the same facts until the run leaves Running (the held point is read again for kResumeGateRecheckMs first).
static int TicksToPause(Run& r, Facts& f, int cap = 30)
{
    int n = 0;
    while (r.state == State::Running && n < cap)
    {
        Tick(r, f);
        ++n;
    }
    return n;
}

// Drives ticks until the gate asks for the point's read; returns whether it did within a few ticks.
static bool AsksForRead(Run& r, Facts& f)
{
    for (int i = 0; i < 40 && r.state == State::Running; ++i)
    {
        Tick(r, f);
        if (r.rescueScanWanted)
            return true;
    }
    return false;
}

static void TestHeldPointPausesAfterResume()
{
    DungeonPlan plan;
    Run r = PausedAtMove(plan);
    CHECK(Resume(r));
    CHECK(r.resumeGateOn);
    Facts f = Far();
    CHECK(AsksForRead(r, f));
    CHECK(r.rescueScanX == 200.0f); // the read is for the move's point, not for the lead
    // The live units of the logged read stand 10.4 and 12.8 yd off the point, 190+ yd from the lead: both within reach 20 + 8.
    ReadFor(f, plan.steps[1], {10.4f, 12.8f});
    Tick(r, f);
    CHECK(r.state == State::Running); // a held point is read again before it pauses
    int const n = TicksToPause(r, f);
    CHECK(n >= 5 && n <= 8); // about kResumeGateRecheckMs of ticks
    CHECK(r.state == State::Paused);
    CHECK(r.note.find("live pack") != std::string::npos);
    CHECK(r.note.find("200") != std::string::npos);
    CHECK(r.note.find("pull it or skip") != std::string::npos);
    CHECK(!r.resumeGateOn);
    // A second resume finds it held again and pauses again: the operator pulls it or skips.
    CHECK(Resume(r));
    Facts g = Far();
    CHECK(AsksForRead(r, g));
    ReadFor(g, plan.steps[1], {10.4f});
    TicksToPause(r, g);
    CHECK(r.state == State::Paused && r.note.find("live pack") != std::string::npos);
}

static void TestClearPointWalksAndOnlyTheFirstMoveIsGated()
{
    DungeonPlan plan;
    Run r = PausedAtMove(plan);
    CHECK(Resume(r));
    Facts f = Far();
    CHECK(AsksForRead(r, f));
    // The same unit 29 yd off the point: beyond reach 20 + 8, the point is clear.
    ReadFor(f, plan.steps[1], {29.0f});
    Tick(r, f);
    CHECK(r.resumeGateOn); // one clear read is confirmed by a second
    Tick(r, f);
    CHECK(!GatePause(r));
    CHECK(!r.resumeGateOn);
    // The next move (step 2) is not gated, a live pack on its read or not.
    r.step = 2;
    ResetStep(r);
    Facts g = Far();
    ReadFor(g, plan.steps[2], {3.0f});
    r.rescueScanWanted = false;
    for (int i = 0; i < 6; ++i)
        Tick(r, g);
    CHECK(!GatePause(r));
    CHECK(!r.rescueScanWanted);
}

// A patrol that crosses the point at the first read moves on: the re-read clears it and the run walks.
static void TestATransientUnitClearsOnTheReread()
{
    DungeonPlan plan;
    Run r = PausedAtMove(plan);
    CHECK(Resume(r));
    Facts f = Far();
    CHECK(AsksForRead(r, f));
    ReadFor(f, plan.steps[1], {5.0f});
    Tick(r, f);
    Tick(r, f);
    CHECK(r.state == State::Running && r.resumeGateOn); // still reading
    ReadFor(f, plan.steps[1], {}); // the patrol moved on
    Tick(r, f);
    Tick(r, f);
    CHECK(!GatePause(r));
    CHECK(!r.resumeGateOn);
    for (int i = 0; i < 10; ++i)
        Tick(r, f);
    CHECK(!GatePause(r));
}

// A patrol that steps out of reach for ONE read and comes back: the move does not walk on that single clear read.
static void TestOneClearReadDoesNotLetTheMoveWalk()
{
    DungeonPlan plan;
    Run r = PausedAtMove(plan);
    CHECK(Resume(r));
    Facts f = Far();
    CHECK(AsksForRead(r, f));
    ReadFor(f, plan.steps[1], {5.0f});
    Tick(r, f);
    ReadFor(f, plan.steps[1], {}); // clear at one read
    Tick(r, f);
    CHECK(r.resumeGateOn && r.state == State::Running);
    ReadFor(f, plan.steps[1], {5.0f}); // the patrol is back: the clear count starts over
    Tick(r, f);
    ReadFor(f, plan.steps[1], {}); // clear again, once: two clear reads that are not consecutive do not add up
    Tick(r, f);
    CHECK(r.resumeGateOn && r.state == State::Running);
    ReadFor(f, plan.steps[1], {5.0f});
    TicksToPause(r, f);
    CHECK(r.state == State::Paused && r.note.find("live pack") != std::string::npos);
}

// The plan's own next target holds the point: a direct move before a pull, a boss row, an escort or event row.
static void TestOwnNextTargetsAreNoRefusal()
{
    for (PlanStepKind const kind : {PlanStepKind::Pull, PlanStepKind::Boss, PlanStepKind::Hold})
        for (PlanStepKind const move : {PlanStepKind::Move, PlanStepKind::MoveDirect})
        {
            DungeonPlan plan;
            PlanStep m = MoveAt(200.0f);
            m.kind = move;
            PlanStep t = PullAt(215.0f, 10419);
            t.kind = kind;
            plan.steps = {MoveAt(10.0f), m, t};
            for (std::size_t i = 0; i < plan.steps.size(); ++i)
                plan.steps[i].seq = static_cast<std::uint32_t>(i);
            Run r = Start(&plan, 1);
            r.state = State::Paused;
            CHECK(Resume(r));
            Facts f = Far();
            CHECK(AsksForRead(r, f));
            ReadFor(f, plan.steps[1], {15.0f});
            f.rescueReach[0].entry = 10419;
            TicksToPause(r, f, 12);
            CHECK(!GatePause(r));
            CHECK(!r.resumeGateOn);
        }
}

// A resume on a pull row arms nothing, so the move after its fight is not gated; a landing hands the gate to the next move.
static void TestTheGateIsOnlyForTheFirstMove()
{
    DungeonPlan plan;
    plan.steps = {MoveAt(10.0f), PullAt(100.0f, 10419), MoveAt(200.0f)};
    Run r = Start(&plan, 1);
    r.state = State::Paused;
    CHECK(Resume(r));
    CHECK(!r.resumeGateOn);
    NextStep(r, "pack cleared");
    CHECK(r.step == 2 && !r.resumeGateOn);
    // A landing on a move the party stands on: the gate waits for the next move that walks.
    DungeonPlan p2;
    p2.steps = {MoveAt(0.0f), MoveAt(200.0f), PullAt(320.0f, 10419)};
    Run w = Start(&p2, 0);
    WipeReturnLanded(w, 0, "landed");
    Facts f = Far();
    f.leadX = 0.0f;
    Tick(w, f); // the lead stands on step 0's point
    CHECK(w.resumeGateStandOn);
    NextStep(w, "arrived");
    CHECK(w.step == 1 && w.resumeGateOn);
}

static void TestKeyOffIsTheOldWalk()
{
    DungeonPlan plan;
    Run r = PausedAtMove(plan);
    CHECK(Resume(r));
    Facts f = Far();
    f.resumeLiveGate = false;
    for (int i = 0; i < 40; ++i)
    {
        ReadFor(f, plan.steps[1], {3.0f}); // a pack right on the point: the old walk ignores it
        Tick(r, f);
        CHECK(!GatePause(r));
    }
    CHECK(!r.rescueScanWanted);
    CHECK(!r.resumeGateOn);
}

static void TestUnreadPointPausesOnceThenWalks()
{
    DungeonPlan plan;
    Run r = PausedAtMove(plan);
    CHECK(Resume(r));
    Facts f = Far(); // no read ever answers: a scan the glue refused (an unloaded grid)
    for (int i = 0; i < 60 && r.state == State::Running; ++i)
        Tick(r, f);
    CHECK(r.state == State::Paused);
    CHECK(r.note.find("could not be read") != std::string::npos);
    CHECK(Resume(r));
    for (int i = 0; i < 60 && r.state == State::Running; ++i)
        Tick(r, f);
    CHECK(!GatePause(r));
}

static void TestPacksOfThePlansOwnNextPullAreNoRefusal()
{
    DungeonPlan plan;
    plan.steps = {MoveAt(10.0f), MoveAt(200.0f), PullAt(215.0f, 10419)};
    for (std::size_t i = 0; i < plan.steps.size(); ++i)
        plan.steps[i].seq = static_cast<std::uint32_t>(i); // the plan's own order: the pull comes after the move
    Run r = Start(&plan, 1);
    r.state = State::Paused;
    CHECK(Resume(r));
    Facts f = Far();
    CHECK(AsksForRead(r, f));
    ReadFor(f, plan.steps[1], {15.0f}); // the pull step's own entry, standing at its point: the pull takes it from there
    f.rescueReach[0].entry = 10419;
    Tick(r, f);
    Tick(r, f);
    CHECK(!GatePause(r));
    CHECK(!r.resumeGateOn);
}

static void TestAWipeReturnLandingArmsTheGate()
{
    DungeonPlan plan;
    plan.steps = {MoveAt(10.0f), MoveAt(200.0f), PullAt(320.0f, 10419)};
    Run r = Start(&plan, 2);
    CHECK(!r.resumeGateOn);
    WipeReturnLanded(r, 1, "landed");
    CHECK(r.resumeGateOn && r.step == 1);
    // A run that goes on to a pull has used the gate up.
    NextStep(r, "arrived");
    CHECK(r.step == 2 && !r.resumeGateOn);
}

static void TestTheGlueReadRule()
{
    // A scan over an unloaded grid is no read: the old code answered it with an empty list, which read as "no hostile here".
    CHECK(kRescueEvadeVisitYd > kRescueScanYd); // an evader is found by its home even while it stands out past the filter
    CHECK(!fx::RescueScanIsRead(false));
    CHECK(fx::RescueScanIsRead(true));
    // A creature running home holds the point at its home; one that is not evading holds where it stands.
    fx::HoldSpot const now{300.0f, 0.0f, 0.0f}, home{205.0f, 0.0f, 0.0f};
    fx::HoldSpot const evading = fx::RescueHoldSpot(true, now, home);
    fx::HoldSpot const standing = fx::RescueHoldSpot(false, now, home);
    CHECK(evading.x == 205.0f && standing.x == 300.0f);
    StandPackReach u;
    u.reachYd = 20.0f;
    u.x = evading.x;
    CHECK(LiveHostileHoldsPoint(u, 200.0f, 0.0f, 0.0f));
    u.x = standing.x;
    CHECK(!LiveHostileHoldsPoint(u, 200.0f, 0.0f, 0.0f));
}

// Live Stratholme (strat-live-3): a lone Plagued Insect (normal rank, no plan row lists it) 9.9 yd from the point held every resume. The glue
// leaves out the units that cannot threaten the party (fx::RescueUnitIgnored) and builds the read from the rest; a real pack still holds.
struct Seen
{
    float yd;
    fx::RescueUnitObs obs;
};
static void ReadFromGlue(Facts& f, const PlanStep& p, std::vector<Seen> const& seen, std::uint32_t partyLevel)
{
    f.rescueRead = true;
    f.rescueReadX = p.x;
    f.rescueReadY = p.y;
    f.rescueReadZ = p.z;
    f.rescueReach.clear();
    std::uint32_t guid = 500;
    for (Seen const& u : seen)
    {
        if (fx::RescueUnitIgnored(u.obs, partyLevel))
            continue;
        StandPackReach r;
        r.guid = guid++;
        r.entry = 10461;
        r.x = p.x + u.yd;
        r.y = p.y;
        r.z = p.z;
        r.reachYd = 20.0f;
        f.rescueReach.push_back(r);
    }
}

static fx::RescueUnitObs Insect()
{
    fx::RescueUnitObs o;
    o.normalRank = true;
    o.level = 55;
    return o;
}

static fx::RescueUnitObs Elite60()
{
    fx::RescueUnitObs o;
    o.level = 60;
    return o;
}

static void TestUnitsThatCannotThreatenAreLeftOutOfTheRead()
{
    CHECK(fx::GreyLevel(60) == 47 && fx::GreyLevel(30) == 22 && fx::GreyLevel(5) == 0);
    CHECK(fx::RescueUnitIgnored(Insect(), 60)); // normal rank, no plan row lists it
    fx::RescueUnitObs listed = Insect();
    listed.planListed = true;
    CHECK(!fx::RescueUnitIgnored(listed, 60)); // a plan row lists it: part of the run
    CHECK(!fx::RescueUnitIgnored(Elite60(), 60));
    fx::RescueUnitObs grey = Elite60();
    grey.level = 47;
    CHECK(fx::RescueUnitIgnored(grey, 60)); // grey to the party
    grey.level = 48;
    CHECK(!fx::RescueUnitIgnored(grey, 60));
    for (int i = 0; i < 5; ++i)
    {
        fx::RescueUnitObs o = Elite60();
        (i == 0 ? o.ambient : i == 1 ? o.passive : i == 2 ? o.unattackable : i == 3 ? o.civilian : o.trigger) = true;
        CHECK(fx::RescueUnitIgnored(o, 60));
    }
    DungeonPlan plan;
    plan.steps = {MoveAt(10.0f), PullAt(100.0f, 10419)};
    CHECK(PlanListsEntry(&plan, 10419) && !PlanListsEntry(&plan, 10461) && !PlanListsEntry(nullptr, 10419) && !PlanListsEntry(&plan, 0));
}

static void TestALoneInsectNoLongerStallsTheGateButARealPackStillPauses()
{
    DungeonPlan plan;
    // The insect alone at 9.9 yd: the read is empty, the move walks.
    Run a = PausedAtMove(plan);
    CHECK(Resume(a));
    Facts f = Far();
    CHECK(AsksForRead(a, f));
    ReadFromGlue(f, plan.steps[1], {{9.9f, Insect()}}, 60);
    CHECK(f.rescueReach.empty());
    TicksToPause(a, f, 12);
    CHECK(!GatePause(a));
    CHECK(!a.resumeGateOn);
    // The insect beside a real pack (a level-60 elite 12 yd off): the gate still pauses.
    Run b = PausedAtMove(plan);
    CHECK(Resume(b));
    Facts g = Far();
    CHECK(AsksForRead(b, g));
    ReadFromGlue(g, plan.steps[1], {{9.9f, Insect()}, {12.0f, Elite60()}}, 60);
    CHECK(g.rescueReach.size() == 1);
    TicksToPause(b, g);
    CHECK(GatePause(b) && b.note.find("live pack") != std::string::npos);
}

static void TestTheReadAroundThePointSeesPacksFarFromTheLead()
{
    DungeonPlan plan;
    plan.steps = {MoveAt(10.0f), MoveAt(300.0f)};
    Run r = Start(&plan, 1);
    Facts f = Far();
    f.leadX = -400.0f; // the lead stands 700 yd from the point
    ReadFor(f, plan.steps[1], {10.4f, 12.8f});
    CHECK(PointNearLivePack(r, f.team, 300.0f, 0.0f, 0.0f, &f, nullptr, nullptr, true));
    ReadFor(f, plan.steps[1], {26.0f}); // inside reach 20 + kLiveHostileMarginYd 8: held
    CHECK(PointNearLivePack(r, f.team, 300.0f, 0.0f, 0.0f, &f, nullptr, nullptr, true));
    ReadFor(f, plan.steps[1], {28.1f});
    CHECK(!PointNearLivePack(r, f.team, 300.0f, 0.0f, 0.0f, &f, nullptr, nullptr, true));
}

int main()
{
    TestHeldPointPausesAfterResume();
    TestClearPointWalksAndOnlyTheFirstMoveIsGated();
    TestATransientUnitClearsOnTheReread();
    TestOneClearReadDoesNotLetTheMoveWalk();
    TestOwnNextTargetsAreNoRefusal();
    TestTheGateIsOnlyForTheFirstMove();
    TestKeyOffIsTheOldWalk();
    TestUnreadPointPausesOnceThenWalks();
    TestPacksOfThePlansOwnNextPullAreNoRefusal();
    TestAWipeReturnLandingArmsTheGate();
    TestTheGlueReadRule();
    TestUnitsThatCannotThreatenAreLeftOutOfTheRead();
    TestALoneInsectNoLongerStallsTheGateButARealPackStillPauses();
    TestTheReadAroundThePointSeesPacksFarFromTheLead();
    std::cout << "resume live gate (#1013): ok\n";
    return 0;
}
