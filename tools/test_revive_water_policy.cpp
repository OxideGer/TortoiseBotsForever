// Standalone regression test for the dungeon run's water teleport of a revived member (ReviveWaterPolicy.h): it may only
// fire for a member in its post-revive run-back, on the lead's map, in water, out of combat, with no boss movement claim and
// no breath surfacing, and only after 30 s without 5 yd of progress toward the lead. A blocked tick (a fight, a boss claim,
// a surfacing) keeps the clock: only real progress restarts it.
//
// Build and run:
//   g++ -std=c++17 -Wall -Wextra -I. tools/test_revive_water_policy.cpp -o /tmp/test_revive_water
//   /tmp/test_revive_water

#include "ai/playerbot/policy/dungeon/ReviveWaterPolicy.h"

#include <cstdio>
#include <cstdlib>

using namespace ai::revwater;

static int checks = 0;
#define CHECK(cond) do { \
    ++checks; \
    if (!(cond)) { \
        std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        std::exit(1); \
    } \
} while (0)

static Gate Eligible()
{
    Gate gate;
    gate.swimOn = true;
    gate.runningBack = true;
    gate.sameMap = true;
    gate.inWater = true;
    return gate;
}

// The swim feature is opt-in (AiPlayerbot.DungeonRunSwim): switched off, the run behaves as it always did and no water
// teleport is armed.
static void TestSwimOffIsNotTracked()
{
    Gate gate = Eligible();
    gate.swimOn = false;
    CHECK(!Tracked(gate));
    CHECK(!MayFire(gate));
}

// (a) A member that rejoined (BotMgr's run-back flag is off) is not watched, whatever the water or the clock says.
static void TestRejoinedIsNotTracked()
{
    Gate gate = Eligible();
    gate.runningBack = false;
    CHECK(!Tracked(gate));
    CHECK(!MayFire(gate));
}

// The water teleport needs water: a member on dry land waits for the run's own encouragement.
static void TestDryLandIsNotTracked()
{
    Gate gate = Eligible();
    gate.inWater = false;
    CHECK(!Tracked(gate));
    CHECK(!MayFire(gate));
}

// A member on another map is not a water run-back in this instance: the distance measures nothing and the teleport would
// summon a bot from outside the dungeon.
static void TestAnotherMapIsNotTracked()
{
    Gate gate = Eligible();
    gate.sameMap = false;
    CHECK(!Tracked(gate));
    CHECK(!MayFire(gate));
}

// (b) A member in a fight is not moved, and neither is one whose run is fighting.
static void TestCombatBlocks()
{
    Gate gate = Eligible();
    gate.inCombat = true;
    CHECK(Tracked(gate));   // still on its run-back: the clock keeps running
    CHECK(!MayFire(gate));
}

// (c) The boss-tactics movement owner keeps its member: the tank, post healer, kill-pick reach, seat or spread.
static void TestBossOwnerBlocks()
{
    Gate gate = Eligible();
    gate.bossMovementOwner = true;
    CHECK(Tracked(gate));
    CHECK(!MayFire(gate));
}

// (d) A member coming up for air owns its own movement, so the teleport waits, but the wait is not progress: the clock is not
// restarted by a surfacing (the old rule restarted on any 1 yd of movement and a bobbing bot could never be rescued).
static void TestBreathSurfacingBlocksButKeepsTheClock()
{
    Gate gate = Eligible();
    gate.surfacingForBreath = true;
    CHECK(Tracked(gate));
    CHECK(!MayFire(gate));

    Watch watch;
    CHECK(Tick(watch, 60.0f, 1000) == Step::Waiting);
    CHECK(Tick(watch, 60.0f, 1000 + 30000) == Step::Fire);  // the clock ran while surfacing
    gate.surfacingForBreath = false;
    CHECK(MayFire(gate));                                   // the next tick may rescue it
}

// A blocked window that has run out fires on the first tick nothing blocks it any more.
static void TestBlockedWindowFiresWhenItClears()
{
    Gate gate = Eligible();
    Watch watch;
    CHECK(Tick(watch, 60.0f, 1000) == Step::Waiting);
    gate.inCombat = true;
    CHECK(Tick(watch, 60.0f, 1000 + 15000) == Step::Waiting);
    CHECK(!MayFire(gate));
    CHECK(Tick(watch, 60.0f, 1000 + 30000) == Step::Fire);  // due, but the fight holds it back
    CHECK(!MayFire(gate));
    gate.inCombat = false;
    CHECK(MayFire(gate));
    CHECK(Tick(watch, 60.0f, 1000 + 45000) == Step::Fire);  // still due on the tick the fight is over
}

// The plain revived member in water with nothing else running is the one case that is watched and may fire.
static void TestPlainRunBackIsWatched()
{
    CHECK(Tracked(Eligible()));
    CHECK(MayFire(Eligible()));
}

// 30 s is the whole grace: a window that started and then passed without progress fires.
static void TestNoProgressIn30sFires()
{
    Watch watch;
    CHECK(Tick(watch, 60.0f, 1000) == Step::Waiting);
    CHECK(Tick(watch, 59.5f, 1000 + 29999) == Step::Waiting);
    CHECK(Tick(watch, 59.5f, 1000 + 30000) == Step::Fire);
}

// 5 yd closer within the window is progress: the clock starts again from the new distance and gives a full window.
static void TestFiveYardsProgressRestarts()
{
    Watch watch;
    CHECK(Tick(watch, 60.0f, 1000) == Step::Waiting);
    CHECK(Tick(watch, 56.0f, 1000 + 29000) == Step::Waiting);   // 4 yd is not progress yet
    CHECK(Tick(watch, 55.0f, 1000 + 30000) == Step::Waiting);   // exactly 5 yd: a new window
    CHECK(Tick(watch, 55.0f, 1000 + 59000) == Step::Waiting);   // 29 s into the new window
    CHECK(Tick(watch, 55.0f, 1000 + 60000) == Step::Fire);      // 30 s with no further progress
}

// Bobbing on the surface moves the 3D distance to the lead by about a yard either way: it is not progress and cannot hold
// the clock back forever.
static void TestBobbingIsNoProgress()
{
    Watch watch;
    CHECK(Tick(watch, 40.0f, 1000) == Step::Waiting);
    CHECK(Tick(watch, 39.2f, 1000 + 10000) == Step::Waiting);
    CHECK(Tick(watch, 40.8f, 1000 + 20000) == Step::Waiting);
    CHECK(Tick(watch, 39.2f, 1000 + 30000) == Step::Fire);
}

// A member that drifts away gets no new window: distance growing is not progress either.
static void TestDriftingAwayDoesNotRestart()
{
    Watch watch;
    CHECK(Tick(watch, 40.0f, 1000) == Step::Waiting);
    CHECK(Tick(watch, 55.0f, 1000 + 20000) == Step::Waiting);
    CHECK(Tick(watch, 70.0f, 1000 + 30000) == Step::Fire);
}

int main()
{
    TestSwimOffIsNotTracked();
    TestRejoinedIsNotTracked();
    TestDryLandIsNotTracked();
    TestAnotherMapIsNotTracked();
    TestCombatBlocks();
    TestBossOwnerBlocks();
    TestBreathSurfacingBlocksButKeepsTheClock();
    TestBlockedWindowFiresWhenItClears();
    TestPlainRunBackIsWatched();
    TestNoProgressIn30sFires();
    TestFiveYardsProgressRestarts();
    TestBobbingIsNoProgress();
    TestDriftingAwayDoesNotRestart();
    std::printf("test_revive_water_policy: %d checks passed\n", checks);
    return 0;
}
