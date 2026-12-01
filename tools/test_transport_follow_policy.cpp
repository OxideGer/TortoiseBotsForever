// Standalone test for the follow-time transport decision
// (runtime/policy/movement/TransportFollowPolicy.h): walk onto the master's boat,
// zeppelin, tram or lift and board beside it, step off with a landed master, wait
// for a platform out of reach or a falling master, and drop stale transport
// state instead of freezing.
//
// Build and run:
//   g++ -std=c++17 -Wall -Wextra tools/test_transport_follow_policy.cpp -o /tmp/test_transport_follow
//   /tmp/test_transport_follow

#include "../runtime/policy/movement/TransportFollowPolicy.h"

#include <cstdio>
#include <cstdlib>

using ai::TransportFollowPolicy::DecideTransportFollow;
using ai::TransportFollowPolicy::TransportFollowInput;
using ai::TransportFollowPolicy::TransportFollowStep;

static int checks = 0;
#define CHECK(cond) do { \
    ++checks; \
    if (!(cond)) { \
        std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        std::exit(1); \
    } \
} while (0)

static TransportFollowInput Base()
{
    TransportFollowInput in;
    in.sameMap = true;
    in.distance2d = 5.0f;
    in.sightDistance = 60.0f;
    in.distance3d = 5.0f;
    in.boardDistance = 15.0f;
    return in;
}

// Both on solid ground, or both on the same platform: following handles it.
static void TestNothingToDo()
{
    CHECK(DecideTransportFollow(Base()) == TransportFollowStep::None);

    TransportFollowInput same = Base();
    same.botAboard = true;
    same.masterAboard = true;
    same.sameTransport = true;
    CHECK(DecideTransportFollow(same) == TransportFollowStep::None);
}

// A master on another map is the host catch-up's job, never a boarding.
static void TestOtherMap()
{
    TransportFollowInput in = Base();
    in.masterAboard = true;
    in.sameTransport = false;
    in.sameMap = false;
    CHECK(DecideTransportFollow(in) == TransportFollowStep::None);
}

// The master steps onto a docked boat near the bot: walk onto the deck, and become a passenger only once the deck is
// under the bot's feet (never a teleport, never by nearness alone: review of 1139adb93, high 2).
static void TestBoardNear()
{
    TransportFollowInput in = Base();
    in.masterAboard = true;
    in.sameTransport = false;
    in.distance3d = 4.0f;
    CHECK(DecideTransportFollow(in) == TransportFollowStep::Approach);
    in.distance3d = 0.5f;          // beside the master at the railing, but on the dock
    CHECK(DecideTransportFollow(in) == TransportFollowStep::Approach);
    in.botOnMasterDeck = true;
    CHECK(DecideTransportFollow(in) == TransportFollowStep::Board);
    in.distance3d = 12.0f;         // on the far end of the deck
    CHECK(DecideTransportFollow(in) == TransportFollowStep::Board);
    in.distance3d = 20.0f;         // a deck reading beyond reach is never boarded from here
    CHECK(DecideTransportFollow(in) == TransportFollowStep::Wait);
}

// The platform is beside the bot in 2D but high above (or deep below): the
// bot holds at the edge and never snaps across the shaft.
static void TestPlatformOutOfReach()
{
    TransportFollowInput above = Base();
    above.masterAboard = true;
    above.sameTransport = false;
    above.distance2d = 6.0f;
    above.distance3d = 22.0f;
    CHECK(DecideTransportFollow(above) == TransportFollowStep::Wait);

    TransportFollowInput below = above;
    below.distance3d = 40.0f;
    CHECK(DecideTransportFollow(below) == TransportFollowStep::Wait);
}

// The board gate is inclusive: a platform exactly at the limit is still reachable.
static void TestBoardLimit()
{
    TransportFollowInput atLimit = Base();
    atLimit.masterAboard = true;
    atLimit.sameTransport = false;
    atLimit.distance3d = 15.0f;
    CHECK(DecideTransportFollow(atLimit) == TransportFollowStep::Approach);

    atLimit.distance3d = 15.1f;
    CHECK(DecideTransportFollow(atLimit) == TransportFollowStep::Wait);
}

// A master beyond sight never pulls the bot after it.
static void TestMasterOutOfSight()
{
    TransportFollowInput in = Base();
    in.masterAboard = true;
    in.sameTransport = false;
    in.distance2d = 65.0f;
    CHECK(DecideTransportFollow(in) == TransportFollowStep::None);

    in.distance2d = 60.0f;
    CHECK(DecideTransportFollow(in) == TransportFollowStep::Approach);
}

// The master steps off onto solid ground: the bot steps off too.
static void TestLeave()
{
    TransportFollowInput in = Base();
    in.botAboard = true;
    in.sameTransport = false;
    CHECK(DecideTransportFollow(in) == TransportFollowStep::Leave);
}

// A bot left riding while its master is out of sight stays aboard; only a
// visible master pulls it off the platform.
static void TestNoLeaveOutOfSight()
{
    TransportFollowInput in = Base();
    in.botAboard = true;
    in.sameTransport = false;
    in.distance2d = 120.0f;
    CHECK(DecideTransportFollow(in) == TransportFollowStep::None);
}

// Both aboard different platforms (a ride that ended somewhere else): board the
// master's when it is in reach, hold otherwise.
static void TestDifferentPlatforms()
{
    TransportFollowInput in = Base();
    in.botAboard = true;
    in.masterAboard = true;
    in.sameTransport = false;
    CHECK(DecideTransportFollow(in) == TransportFollowStep::Approach);
    in.botOnMasterDeck = true;
    CHECK(DecideTransportFollow(in) == TransportFollowStep::Board);
    in.botOnMasterDeck = false;

    in.distance3d = 30.0f;
    CHECK(DecideTransportFollow(in) == TransportFollowStep::Wait);
}

// Stale transport state with no transport behind it is cleared, never turned
// into a teleport, whether or not the master is aboard.
static void TestStaleTransport()
{
    TransportFollowInput in = Base();
    in.botStaleTransport = true;
    CHECK(DecideTransportFollow(in) == TransportFollowStep::DetachStale);

    in.masterAboard = true;
    in.sameTransport = false;
    CHECK(DecideTransportFollow(in) == TransportFollowStep::DetachStale);
}

// Review of 666975d9f (medium): a master who jumped off a zeppelin (falling) or stands far below the deck is not
// "on the ground beside the bot": the bot stays aboard until the master has landed within reach.
static void TestNoLeaveToAFallingOrDistantMaster()
{
    TransportFollowInput in = Base();
    in.botAboard = true;
    in.sameTransport = false;
    in.masterFalling = true;
    CHECK(DecideTransportFollow(in) == TransportFollowStep::Wait);
    in.masterFalling = false;
    in.distance2d = 10.0f;
    in.distance3d = 80.0f;      // landed far below the zeppelin
    CHECK(DecideTransportFollow(in) == TransportFollowStep::Wait);
    in.distance3d = 15.0f;
    CHECK(DecideTransportFollow(in) == TransportFollowStep::Leave);
    in.distance3d = 15.1f;
    CHECK(DecideTransportFollow(in) == TransportFollowStep::Wait);
}

// Review of 05d514bec (medium): the way off a platform is walked only along a complete navmesh path ending at the
// master; a failed or partial path (a railing, a gap) keeps the bot aboard.
static void TestExitPathMustBeComplete()
{
    using ai::TransportFollowPolicy::ExitPathUsable;
    CHECK(ExitPathUsable(true, true, 5, 0.5f));
    CHECK(ExitPathUsable(true, true, 2, 2.0f));
    CHECK(!ExitPathUsable(false, true, 5, 0.5f));    // no path calculated
    CHECK(!ExitPathUsable(true, false, 2, 0.5f));    // the core's straight fallback (not a normal path)
    CHECK(!ExitPathUsable(true, true, 1, 0.0f));
    CHECK(!ExitPathUsable(true, true, 6, 2.5f));     // ends short of the master (behind the railing)
}

int main()
{
    TestNothingToDo();
    TestOtherMap();
    TestBoardNear();
    TestPlatformOutOfReach();
    TestBoardLimit();
    TestMasterOutOfSight();
    TestLeave();
    TestNoLeaveOutOfSight();
    TestDifferentPlatforms();
    TestStaleTransport();
    TestNoLeaveToAFallingOrDistantMaster();
    TestExitPathMustBeComplete();
    std::printf("transport_follow_policy: %d checks passed\n", checks);
    return 0;
}
