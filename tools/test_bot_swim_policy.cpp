#include "../ai/playerbot/policy/move/BotSwimPolicy.h"

#include <cmath>
#include <cstdlib>
#include <iostream>

#define CHECK(x) do { \
    if (!(x)) { \
        std::cerr << "Assertion failed at line " << __LINE__ << ": " #x "\n"; \
        std::exit(1); \
    } \
} while (0)

using namespace ai::BotSwimPolicy;

namespace
{
    constexpr float kClose = 1e-4f;
    // The core's default collision height (DEFAULT_COLLISION_HEIGHT), which the snapshot's drowning check and the liquid bands use.
    constexpr float kBody = 2.03f;
}

// The float depth follows the body height, with a floor and a cap; the head stays out of the water (the depth is under the collision
// height the core uses for its UNDER_WATER band) and under the snapshot's drowning height.
static void TestSwimDepthKeepsHeadOut()
{
    CHECK(std::fabs(SwimDepth(kBody) - kBody * 0.6f) < kClose);
    CHECK(SwimDepth(kBody) < kBody);
    CHECK(SwimDepth(kBody) < 2.03f);
    // A short body is raised to the minimum.
    CHECK(std::fabs(SwimDepth(0.5f) - kSwimMinDepth) < kClose);
    // A tall body is capped.
    CHECK(std::fabs(SwimDepth(3.0f) - kSwimMaxDepth) < kClose);
    CHECK(SwimDepth(3.0f) < 2.03f);
    // Never under the minimum, never over the cap.
    CHECK(SwimDepth(0.0f) == kSwimMinDepth);
    CHECK(SwimDepth(100.0f) == kSwimMaxDepth);
}

// The swim z sits one float depth under the surface, so it lies above the floor of a deep pool: a goal there is not under the lake
// bed. Shallow water is waded, not swum.
static void TestDeepWaterAndSwimZ()
{
    CHECK(std::fabs(SwimZ(10.0f, kBody) - (10.0f - kBody * 0.6f)) < kClose);
    // A 2.1 yd pool is deep; the swim z floats above its floor.
    CHECK(IsDeep(10.0f, 7.9f, kBody));
    CHECK(SwimZ(10.0f, kBody) > 7.9f);
    // A 1.5 yd pool is waded on the floor.
    CHECK(!IsDeep(10.0f, 8.5f, kBody));
    // Exactly one body deep is not deep (the core still reports IN_WATER there).
    CHECK(!IsDeep(10.0f, 10.0f - kBody, kBody));
    CHECK(IsDeep(10.0f, 10.0f - kBody - 0.01f, kBody));
    // A floor above the surface is dry land, never deep water.
    CHECK(!IsDeep(0.0f, 5.0f, kBody));
}

// A bot left on the navmesh's water polygon stands on the surface: it is settled down to the swim z, and a route point on the
// surface is lowered. A point already at the swim z is left alone.
static void TestNeverStandsOnTheWater()
{
    float const level = 10.0f;
    float const swimZ = SwimZ(level, kBody);
    // Standing on top of the water.
    CHECK(NeedsSettle(level, swimZ));
    CHECK(RoutePointNeedsLowering(level, swimZ));
    // A route point a hand's width over the swim z is lowered; one already there is not lowered twice.
    CHECK(RoutePointNeedsLowering(swimZ + 0.06f, swimZ));
    CHECK(!RoutePointNeedsLowering(swimZ + 0.04f, swimZ));
    CHECK(!RoutePointNeedsLowering(swimZ, swimZ));
    // A point under the swim z (a dive to the lake bed) keeps its depth.
    CHECK(!RoutePointNeedsLowering(level - 2.0f, swimZ));
}

// A bot that walked down to the lake floor comes up before it drowns; one already floating is left alone. The tolerance is a hard
// boundary either way.
static void TestSurfacesForBreath()
{
    float const level = 10.0f;
    float const swimZ = SwimZ(level, kBody);
    // On the floor.
    CHECK(NeedsSettle(7.0f, swimZ));
    // Already floating.
    CHECK(!NeedsSettle(swimZ, swimZ));
    CHECK(!NeedsSettle(swimZ + 0.5f, swimZ));
    // Exactly the tolerance, above and below it.
    CHECK(!NeedsSettle(9.0f, 8.25f));
    CHECK(NeedsSettle(9.0f, 8.24f));
}

// An ask well above the surface is for a bridge, pier or ledge over the water, not a goal in it.
static void TestAskedFromAboveIsNotAWaterGoal()
{
    CHECK(!AskedFromAbove(10.0f, 10.0f));
    CHECK(!AskedFromAbove(12.9f, 10.0f));
    CHECK(!AskedFromAbove(13.0f, 10.0f));
    CHECK(AskedFromAbove(13.1f, 10.0f));
    // A bridge over a pool at z = 0.
    CHECK(AskedFromAbove(5.0f, 0.0f));
}

// A goal well under the swim depth is a dive only when it differs from the bot's own level: an object or creature on the lake
// floor is dived for, while a walk step at the bot's own z (or a wander point) swims so the bot comes back up.
static void TestPurposefulDives()
{
    float const swimZ = 9.0f;
    // An object on the floor, from the surface.
    CHECK(IsPurposefulDive(7.4f, swimZ, swimZ));
    // A walk step at the bot's own lowered z: swim, do not stay down.
    CHECK(!IsPurposefulDive(7.4f, 7.4f, swimZ));
    // A surface ask and a point at the swim z both swim.
    CHECK(!IsPurposefulDive(10.0f, swimZ, swimZ));
    CHECK(!IsPurposefulDive(swimZ, swimZ, swimZ));
    // Exactly the dive margin under the swim z is not yet a dive.
    CHECK(!IsPurposefulDive(swimZ - kDiveMargin, swimZ, swimZ));
    // Exactly the dive margin from the bot's own level is not a dive either.
    CHECK(!IsPurposefulDive(swimZ - 2.0f, swimZ - 0.5f, swimZ));
    // Deep enough but too close to the bot's own level: not a dive.
    CHECK(!IsPurposefulDive(7.4f, 8.8f, swimZ));
}

// A lowered point next to a bank can put the leg through the slope; the caller restores it.
static void TestLoweredLegsRestoreWhenUnderTheBank()
{
    // Ground at 9.0 in front of a bank: a sample at 8.5 runs through it.
    CHECK(UnderGround(8.5f, 9.0f));
    // At the limit and above it the leg is clear.
    CHECK(!UnderGround(9.0f - kRouteGroundSlack, 9.0f));
    CHECK(!UnderGround(8.8f, 9.0f));
    CHECK(!UnderGround(9.5f, 9.0f));
}

// A follower settles only where it stays inside its 3D follow range, margin included; otherwise the generator would pull it back
// to the surface at the leader's next step and the settle would repeat.
static void TestFollowSettleKeepsRange()
{
    CHECK(SettleKeepsFollowRange(0.0f, 0.0f, 0.0f, 5.0f));
    CHECK(SettleKeepsFollowRange(4.0f, 0.0f, 0.0f, 5.0f));
    // Exactly the margin-reduced range is out (strict).
    CHECK(!SettleKeepsFollowRange(4.5f, 0.0f, 0.0f, 5.0f));
    // The vertical part counts.
    CHECK(SettleKeepsFollowRange(2.0f, 1.0f, 1.218f, 8.0f));
    CHECK(!SettleKeepsFollowRange(4.0f, 0.0f, 2.5f, 5.0f));
    // A range at or under the margin has no room to settle at all.
    CHECK(!SettleKeepsFollowRange(0.0f, 0.0f, 0.0f, kFollowRangeMargin));
    CHECK(!SettleKeepsFollowRange(0.0f, 0.0f, 0.0f, 0.4f));
}

int main()
{
    TestSwimDepthKeepsHeadOut();
    TestDeepWaterAndSwimZ();
    TestNeverStandsOnTheWater();
    TestSurfacesForBreath();
    TestAskedFromAboveIsNotAWaterGoal();
    TestPurposefulDives();
    TestLoweredLegsRestoreWhenUnderTheBank();
    TestFollowSettleKeepsRange();
    std::cout << "bot swim policy: all tests passed\n";
    return 0;
}
