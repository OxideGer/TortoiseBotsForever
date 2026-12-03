// Standalone check of the stall guards ported from Karrz's bots (ai/playerbot/policy/dungeon/*Stall*Policy.h, TankStillPolicy.h) and of
// the run engine's wiring of them (runtime/DungeonRunPolicy.h: WalkTo, StallNoMotionAllowsRun, StallPartialAnswerAllowsRun,
// NoteMovePathType). The key AiPlayerbot.DungeonRunStallGuards is off in every case that is not about the guards themselves: with the key
// at 0 WalkTo keeps its own retry rule and the guard state is never touched.
//   g++ -std=c++17 -O1 -Wall -Wextra -I. forever/tools/test_karrz_stall_guards.cpp -o /tmp/test_karrz_stall_guards && /tmp/test_karrz_stall_guards
#include "runtime/DungeonRunPolicy.h"
#include "ai/playerbot/policy/dungeon/TankStillPolicy.h"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace DR = TortoiseBots::DungeonRun;
namespace st = ai::stall;

static int g_checks = 0, g_fail = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_fail; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

static bool StartsWith(std::string const& s, char const* prefix)
{
    return s.compare(0, std::char_traits<char>::length(prefix), prefix) == 0;
}

// ---- NoMotionGuard rules ----
static void TestNoMotionDropsAGoalWithoutMotion()
{
    st::NoMotionGuard g;
    // The window expires on the 8th second after it opened: 9, 17, 25 s are windows 1-3 and the 33rd second (window 4) drops
    // the goal; the 32nd second is still inside the last window.
    CHECK(st::NoMotionAllows(g, 7, 1.0f, 2.0f, 1000));    // the clock starts, no window yet
    CHECK(st::NoMotionAllows(g, 7, 1.0f, 2.0f, 9000));    // 1
    CHECK(st::NoMotionAllows(g, 7, 1.0f, 2.0f, 17000));   // 2
    CHECK(st::NoMotionAllows(g, 7, 1.0f, 2.0f, 25000));   // 3
    CHECK(st::NoMotionAllows(g, 7, 1.0f, 2.0f, 32000));   // 7 s later: no window
    CHECK(!st::NoMotionAllows(g, 7, 1.0f, 2.0f, 33000));  // 4: dropped
}

static void TestNoMotionMovingResetsTheWindow()
{
    st::NoMotionGuard g;
    std::uint32_t t = 1000;
    float y = 0.0f;
    for (int i = 0; i < 60; ++i)
    {
        CHECK(st::NoMotionAllows(g, 7, 0.0f, y, t));  // 4 yd every 8 s: motion, never dropped
        y += 4.0f;
        t += 8000;
    }
    CHECK(g.windows == 0);
}

static void TestNoMotionNewGoalAndSubYardJitter()
{
    st::NoMotionGuard g;
    CHECK(st::NoMotionAllows(g, 7, 0.0f, 0.0f, 1000));
    CHECK(st::NoMotionAllows(g, 7, 0.0f, 0.0f, 9000));
    CHECK(g.windows == 1);
    // a new goal starts over
    CHECK(st::NoMotionAllows(g, 8, 0.0f, 0.0f, 9000));
    CHECK(g.windows == 0);
    // jitter under kNoMotionMinMoveYd is no motion: the window counts, the position does not move
    for (int i = 0; i < 4; ++i)
        st::NoMotionAllows(g, 8, 0.5f, 0.5f, 17000 + std::uint32_t(i) * 8000);
    CHECK(g.windows != 0 || g.sinceMs != 0);
}

// ---- PartialRouteStall rules ----
static void TestPartialBudget()
{
    st::PartialRouteStall p;
    CHECK(st::AllowPartialRoute(p, 11, 60.0f));    // the first partial opens the budget, it does not spend it
    for (std::uint32_t i = 0; i < st::kPartialRouteMaxPartials; ++i)
        CHECK(st::AllowPartialRoute(p, 11, 60.0f));
    CHECK(p.stalled == st::kPartialRouteMaxPartials);
    CHECK(!st::AllowPartialRoute(p, 11, 60.0f));   // one past the budget is refused
    // closing in by the gain brings the budget back
    CHECK(st::AllowPartialRoute(p, 12, 60.0f));
    CHECK(p.stalled == 0);
}

static void TestPartialGain()
{
    st::PartialRouteStall p;
    CHECK(st::AllowPartialRoute(p, 11, 100.0f));
    CHECK(st::AllowPartialRoute(p, 11, 99.0f));    // 1 yd: not progress, but still one partial
    CHECK(p.stalled == 1 && std::fabs(p.bestDist - 99.0f) < 0.01f);
    // closing in less than the gain keeps the best distance and still spends a partial
    CHECK(st::AllowPartialRoute(p, 11, 95.0f));    // 4 yd: under kPartialRouteMinGainYd
    CHECK(p.stalled == 2 && std::fabs(p.bestDist - 95.0f) < 0.01f);
    // 5 yd closer refills
    CHECK(st::AllowPartialRoute(p, 11, 89.9f));
    CHECK(p.stalled == 0 && std::fabs(p.bestDist - 89.9f) < 0.01f);
}

static void TestPartialTruncatedRoute()
{
    CHECK(st::PartialIsTruncatedRoute(150.0f, 120.0f));    // far goal: a cut route, walk it
    CHECK(st::PartialIsTruncatedRoute(27.0f, 99.0f));      // ends 72 yd farther than the start: cut by the cap
    CHECK(!st::PartialIsTruncatedRoute(27.0f, 30.0f));     // near and not winding away: off the mesh, refuse
    CHECK(!st::PartialIsTruncatedRoute(20.0f, 20.0f + st::kPartialRouteSlackYd)); // exactly the slack: still refused
}

// ---- TankStill rules ----
static void TestTankStillDue()
{
    st::TankStillWatch w;
    CHECK(st::TankStillDue(w, false, 0, 0.0f, 0.0f, 0.0f, 1000) == 0);   // not watching: no clock
    CHECK(st::TankStillDue(w, true, 33, 1.0f, 2.0f, 3.0f, 1000) == 0);   // first sight: the clock starts
    CHECK(st::TankStillDue(w, true, 33, 1.0f, 2.0f, 3.0f, 30000) == 0);  // 29 s: no line yet
    CHECK(st::TankStillDue(w, true, 33, 1.0f, 2.0f, 3.0f, 31000) == 30000); // 30 s: the line, stood 30 s
    CHECK(st::TankStillDue(w, true, 33, 1.0f, 2.0f, 3.0f, 32000) == 0);  // then once every 30 s
    CHECK(st::TankStillDue(w, true, 33, 1.0f, 2.0f, 3.0f, 61000) == 60000);
    CHECK(st::TankStillDue(w, true, 33, 5.0f, 2.0f, 3.0f, 62000) == 0);   // moved 4 yd: the clock starts over
    CHECK(st::TankStillDue(w, true, 34, 5.0f, 2.0f, 3.0f, 63000) == 0);   // another map: over
    CHECK(st::TankStillDue(w, false, 34, 5.0f, 2.0f, 3.0f, 94000) == 0);  // combat/not watching: over
    CHECK(st::TankStillDue(w, true, 34, 5.0f, 2.0f, 3.0f, 95000) == 0);   // ... and the clock restarts
}

static void TestTankStillReasons()
{
    st::TankStillLimits lim;   // 70 % health, 40/50 yd, 80/60 % mana
    st::TankStillSelf self;
    self.hpPct = 50;
    self.manaPct = 40;

    st::TankStillMember dead;
    dead.name = "Dead";
    dead.alive = false;
    st::TankStillMember ghost;
    ghost.name = "Ghost";
    ghost.alive = false;
    ghost.ghost = true;
    st::TankStillMember away;
    away.name = "Away";
    away.otherMap = true;
    st::TankStillMember healer;
    healer.name = "Heal";
    healer.healer = true;
    healer.yd = 45.0f;
    healer.hpPct = 60;
    healer.manaPct = 50;
    st::TankStillMember dps;
    dps.name = "Dps";
    dps.yd = 55.0f;
    dps.hpPct = 100;
    dps.manaPct = 60;
    st::TankStillMember offline;
    offline.name = "Off";
    offline.online = false;

    std::string const why = st::TankStillReasons(self, {dead, ghost, away, healer, dps, offline}, lim);
    CHECK(why.find("own health 50%") != std::string::npos);
    CHECK(why.find("own mana 40%") != std::string::npos);
    CHECK(why.find("Dead dead") != std::string::npos);
    CHECK(why.find("Ghost dead (running back)") != std::string::npos);
    CHECK(why.find("Away outside the instance") != std::string::npos);
    CHECK(why.find("Heal (healer) far 45 y") != std::string::npos);   // 45 > 40 for a healer
    CHECK(why.find("Heal health 60%") != std::string::npos);
    CHECK(why.find("Heal (healer) mana 50%") != std::string::npos);
    CHECK(why.find("Dps far 55 y") != std::string::npos);              // 55 > 50 for anyone else
    CHECK(why.find("Offline") == std::string::npos);                   // offline is not a wait
    CHECK(why.find("Off") == std::string::npos);

    st::TankStillMember fine;
    fine.name = "Fine";
    fine.healer = true;
    fine.yd = 10.0f;
    fine.hpPct = 100;
    fine.manaPct = 100;
    st::TankStillSelf healthy;
    CHECK(st::TankStillReasons(healthy, {fine}, lim).empty());
}

// ---- the run engine's wiring: the key at 0 changes nothing ----
static DR::Facts StaticLeadFacts(bool guards)
{
    DR::Facts f;
    f.leadX = 0.0f;
    f.leadY = 0.0f;
    f.leadZ = 0.0f;
    f.anyInCombat = false;   // out of combat: no fight ends the walk
    f.stallGuards = guards;
    return f;
}

static void TestWalkToKeyOffIsUnchanged()
{
    DR::Run r;
    DR::Facts const f = StaticLeadFacts(false);
    std::string order;
    // 40 s toward a goal 50 yd away, the lead bot never moving: the existing retry rule pauses with the old stuck note.
    for (int i = 0; i < 40; ++i)
    {
        r.runMs += 1000;
        DR::WalkTo(r, f, 50.0f, 0.0f, 0.0f, false, 1000, order);
    }
    CHECK(r.state == DR::State::Paused);
    CHECK(StartsWith(r.note, "the lead bot is stuck"));
    CHECK(!StartsWith(r.note, "stall:"));
    // the guards left no trace: key 0 never starts their clocks
    CHECK(r.noMotion.goalKey == 0 && r.noMotion.windows == 0 && r.noMotion.sinceMs == 0);
    CHECK(r.partialStall.stalled == 0 && r.partialStall.goalKey == 0);
}

static void TestNoMotionWaitsForTheChain()
{
    // Key on, the lead bot never moving: the guard drops the goal after its four windows (about 33 s), but the walk pauses
    // only when the engine's own retries are spent (36 s), with the guard's note. The old wiring paused at the guard's answer.
    DR::Run r;
    DR::Facts const f = StaticLeadFacts(true);
    std::string order;
    for (int i = 0; i < 35; ++i)
    {
        r.runMs += 1000;
        DR::WalkTo(r, f, 50.0f, 0.0f, 0.0f, false, 1000, order);
    }
    CHECK(r.state == DR::State::Running);
    CHECK(r.noMotionDue);
    for (int i = 0; i < 10 && r.state == DR::State::Running; ++i)
    {
        r.runMs += 1000;
        DR::WalkTo(r, f, 50.0f, 0.0f, 0.0f, false, 1000, order);
    }
    CHECK(r.state == DR::State::Paused);
    CHECK(StartsWith(r.note, "stall:no-motion:"));
}

static void TestNoMotionDoesNotPreemptTheStandInSearch()
{
    // The lead bot's own move fails (an off-mesh point): the engine's stand-in search is asked at the first retry. The
    // no-motion guard's clock runs too, but the walk must not pause before that recovery has been asked and has run.
    ai::DungeonPlan plan;
    ai::PlanStep step;
    step.kind = ai::PlanStepKind::Move;
    step.x = 50.0f;
    step.y = 0.0f;
    step.z = 0.0f;
    ai::NormalizePlanStep(step);
    plan.steps = {step};
    DR::Run r = DR::Start(&plan);
    DR::Facts f = StaticLeadFacts(true);
    f.leadMoveFailed = true;
    f.leadMoveFailReason = "empty-path";
    std::string order;
    for (int i = 0; i < 25; ++i)
    {
        r.runMs += 1000;
        DR::WalkTo(r, f, 50.0f, 0.0f, 0.0f, false, 1000, order);
    }
    CHECK(r.stallStandInWanted); // the engine's own recovery step went out first
    CHECK(r.state == DR::State::Running);
    for (int i = 0; i < 30 && r.state == DR::State::Running; ++i)
    {
        r.runMs += 1000;
        DR::WalkTo(r, f, 50.0f, 0.0f, 0.0f, false, 1000, order);
    }
    CHECK(r.state == DR::State::Paused);
    CHECK(StartsWith(r.note, "stall:no-motion:"));
}

static void TestNoMotionMotionClearsTheDrop()
{
    DR::Run r;
    DR::Facts f = StaticLeadFacts(true);
    std::string order;
    for (int i = 0; i < 35; ++i)
    {
        r.runMs += 1000;
        DR::WalkTo(r, f, 50.0f, 0.0f, 0.0f, false, 1000, order);
    }
    CHECK(r.noMotionDue);
    f.leadX = 3.0f; // it moved after the guard dropped the goal: that drop is not a standstill any more
    r.runMs += 1000;
    DR::WalkTo(r, f, 50.0f, 0.0f, 0.0f, false, 1000, order);
    CHECK(!r.noMotionDue);
}

static void TestPartialWalkGetsItsBudget()
{
    // Key on, every accepted move comes back a partial route: the walk is re-sent past its own three tries and pauses with
    // stall:partial only when the guard's budget (nine answers) is spent; the old wiring paused at the third 12 s retry.
    DR::Run r;
    DR::Facts const f = StaticLeadFacts(true);
    std::string order;
    int moves = 0;
    for (int i = 0; i < 140 && r.state == DR::State::Running; ++i)
    {
        r.runMs += 1000;
        order.clear();
        DR::WalkTo(r, f, 50.0f, 0.0f, 0.0f, false, 1000, order);
        if (!order.empty() && order.compare(0, 5, "move ") == 0)
        {
            DR::NoteMovePathType(r, order, 0x04);
            ++moves;
        }
        if (i == 40)
            CHECK(r.state == DR::State::Running); // 36 s: the old pause point, the budget is not spent yet
    }
    CHECK(r.state == DR::State::Paused);
    CHECK(StartsWith(r.note, "stall:partial:"));
    CHECK(moves >= int(st::kPartialRouteMaxPartials) + 1);
}

static void TestPartialRefusedResendDoesNotLoop()
{
    // One partial answer, then the run's re-sent move is never answered: the budget cannot grow, so the walk must still end
    // instead of being re-sent forever on the first answer's allowance.
    DR::Run r;
    DR::Facts const f = StaticLeadFacts(true);
    std::string order;
    bool fed = false;
    for (int i = 0; i < 80 && r.state == DR::State::Running; ++i)
    {
        r.runMs += 1000;
        order.clear();
        DR::WalkTo(r, f, 50.0f, 0.0f, 0.0f, false, 1000, order);
        if (!fed && !order.empty() && order.compare(0, 5, "move ") == 0)
        {
            DR::NoteMovePathType(r, order, 0x04);
            fed = true;
        }
    }
    CHECK(fed);
    CHECK(r.state == DR::State::Paused);
    CHECK(!StartsWith(r.note, "stall:partial:")); // one answer never claims the nine-route budget
}

static void TestPartialResumeGetsAFreshBudget()
{
    // A stall:partial pause is an ordinary pause: the resume must send the walk with a fresh budget, not pause on the
    // first answer because the old budget is still spent.
    ai::DungeonPlan plan;
    ai::PlanStep step;
    step.kind = ai::PlanStepKind::Move;
    step.x = 50.0f;
    step.y = 0.0f;
    step.z = 0.0f;
    ai::NormalizePlanStep(step);
    plan.steps = {step};
    DR::Run r = DR::Start(&plan);
    DR::Facts const f = StaticLeadFacts(true);
    std::string order;
    auto feed = [&](int ticks)
    {
        for (int i = 0; i < ticks && r.state == DR::State::Running; ++i)
        {
            r.runMs += 1000;
            order.clear();
            DR::WalkTo(r, f, 50.0f, 0.0f, 0.0f, false, 1000, order);
            if (!order.empty() && order.compare(0, 5, "move ") == 0)
                DR::NoteMovePathType(r, order, 0x04);
        }
    };
    feed(140);
    CHECK(r.state == DR::State::Paused);
    CHECK(StartsWith(r.note, "stall:partial:"));
    CHECK(DR::Resume(r));
    feed(40);
    CHECK(r.state == DR::State::Running); // the spent budget is gone with the pause
    CHECK(r.partialStall.stalled < st::kPartialRouteMaxPartials);
}

static void TestPartialKeyOffIgnoresAnswers()
{
    DR::Run r;
    DR::Facts const f = StaticLeadFacts(false);
    std::string order;
    for (int i = 0; i < 40; ++i)
    {
        r.runMs += 1000;
        order.clear();
        DR::WalkTo(r, f, 50.0f, 0.0f, 0.0f, false, 1000, order);
        if (!order.empty() && order.compare(0, 5, "move ") == 0)
            DR::NoteMovePathType(r, order, 0x04);
    }
    CHECK(r.state == DR::State::Paused);
    CHECK(StartsWith(r.note, "the lead bot is stuck"));
    CHECK(r.partialStall.stalled == 0 && r.partialStall.goalKey == 0);
}

static void TestPartialAnswerKeyOffAndOn()
{
    DR::Run off;
    DR::Facts const fOff = StaticLeadFacts(false);
    std::string why;
    off.walkPartialAnswerDue = true;
    off.walkPartialX = 50.0f;
    off.walkPartialY = 0.0f;
    off.walkPartialZ = 0.0f;
    CHECK(DR::StallPartialAnswerAllowsRun(off, fOff, why));
    CHECK(!off.walkPartialAnswerDue);
    CHECK(off.partialStall.stalled == 0 && off.partialStall.goalKey == 0);

    // no answer queued: nothing is counted
    DR::Run on;
    DR::Facts const fOn = StaticLeadFacts(true);
    CHECK(DR::StallPartialAnswerAllowsRun(on, fOn, why));
    CHECK(on.partialStall.goalKey == 0);

    // the first answer opens the budget; the ninth spends it; the tenth is refused
    for (std::uint32_t i = 0; i <= st::kPartialRouteMaxPartials; ++i)
    {
        on.walkPartialAnswerDue = true;
        on.walkPartialX = 50.0f;
        on.walkPartialY = 0.0f;
        on.walkPartialZ = 0.0f;
        CHECK(DR::StallPartialAnswerAllowsRun(on, fOn, why));
    }
    on.walkPartialAnswerDue = true;
    on.walkPartialX = 50.0f;
    on.walkPartialY = 0.0f;
    on.walkPartialZ = 0.0f;
    CHECK(!DR::StallPartialAnswerAllowsRun(on, fOn, why));
    CHECK(StartsWith(why, "stall:partial:"));
}

static void TestPartialBudgetAndGoal()
{
    DR::Run r;
    DR::Facts const f = StaticLeadFacts(true);
    std::string why;
    // no answer for this goal yet: no budget to extend
    CHECK(!DR::StallPartialGoalSeen(r, 50.0f, 0.0f, 0.0f));
    CHECK(!DR::StallPartialBudgetLeft(r, 50.0f, 0.0f, 0.0f));
    // the first answer leaves the whole budget
    r.walkPartialAnswerDue = true;
    r.walkPartialX = 50.0f;
    r.walkPartialY = 0.0f;
    r.walkPartialZ = 0.0f;
    CHECK(DR::StallPartialAnswerAllowsRun(r, f, why));
    CHECK(DR::StallPartialGoalSeen(r, 50.0f, 0.0f, 0.0f));
    CHECK(DR::StallPartialBudgetLeft(r, 50.0f, 0.0f, 0.0f));
    // a different goal (a leg, a new point) is not this walk's goal
    CHECK(!DR::StallPartialGoalSeen(r, 51.0f, 0.0f, 0.0f));
}


static void TestNoMotionWiringKeyOffAndOn()
{
    DR::Run off;
    DR::Facts const fOff = StaticLeadFacts(false);
    std::string why;
    for (int i = 0; i < 40; ++i)
    {
        off.runMs += 1000;
        CHECK(DR::StallNoMotionAllowsRun(off, fOff, 50.0f, 0.0f, 0.0f, why));
    }
    CHECK(why.empty() && off.noMotion.goalKey == 0 && off.noMotion.sinceMs == 0);

    DR::Run on;
    DR::Facts const fOn = StaticLeadFacts(true);
    bool dropped = false;
    for (int i = 0; i < 40 && !dropped; ++i)
    {
        on.runMs += 1000;
        dropped = !DR::StallNoMotionAllowsRun(on, fOn, 50.0f, 0.0f, 0.0f, why);
    }
    CHECK(dropped);
    CHECK(StartsWith(why, "stall:no-motion:"));
}

static void TestGoalKey()
{
    CHECK(DR::StallGoalKey(1.0f, 2.0f, 3.0f) == DR::StallGoalKey(1.0f, 2.0f, 3.0f));
    CHECK(DR::StallGoalKey(1.0f, 2.0f, 3.0f) != DR::StallGoalKey(1.0f, 2.0f, 3.5f));
    // the path type read marks only a partial as partial
    DR::Run r;
    DR::NoteMovePathType(r, "move 1.0 2.0 3.0", 0x04);
    CHECK(r.walkPathPartial);
    DR::NoteMovePathType(r, "move 1.0 2.0 3.0", 0x00);
    CHECK(!r.walkPathPartial);
    DR::NoteMovePathType(r, "move 1.0 2.0 3.0 direct", 0x04);
    CHECK(!r.walkPathPartial);
}

int main()
{
    TestNoMotionDropsAGoalWithoutMotion();
    TestNoMotionMovingResetsTheWindow();
    TestNoMotionNewGoalAndSubYardJitter();
    TestPartialBudget();
    TestPartialGain();
    TestPartialTruncatedRoute();
    TestTankStillDue();
    TestTankStillReasons();
    TestWalkToKeyOffIsUnchanged();
    TestNoMotionWaitsForTheChain();
    TestNoMotionDoesNotPreemptTheStandInSearch();
    TestNoMotionMotionClearsTheDrop();
    TestPartialWalkGetsItsBudget();
    TestPartialRefusedResendDoesNotLoop();
    TestPartialResumeGetsAFreshBudget();
    TestPartialKeyOffIgnoresAnswers();
    TestPartialAnswerKeyOffAndOn();
    TestPartialBudgetAndGoal();
    TestNoMotionWiringKeyOffAndOn();
    TestGoalKey();
    std::printf("test_karrz_stall_guards: %d checks, %d failed\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
