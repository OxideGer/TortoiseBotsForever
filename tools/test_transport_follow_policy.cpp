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
#include "../ai/playerbot/policy/travel/TransportWaitPolicy.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

using ai::TransportFollowPolicy::DecideTransportFollow;
using ai::TransportFollowPolicy::TransportFollowInput;
using ai::TransportFollowPolicy::TransportFollowStep;
using ai::TransportFollowPolicy::DeckSampleReusable;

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
    // A docked platform, its origin within the ride's board reach: the boarding window is open.
    in.platformStopped = true;
    in.distanceToPlatform = 8.0f;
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
    in.deckPointFound = true;
    in.distance3d = 4.0f;
    CHECK(DecideTransportFollow(in) == TransportFollowStep::Approach);
    in.distance3d = 0.5f;          // beside the master at the railing, but on the dock
    CHECK(DecideTransportFollow(in) == TransportFollowStep::Approach);
    in.botOnMasterDeck = true;
    CHECK(DecideTransportFollow(in) == TransportFollowStep::Board);
    in.distance3d = 12.0f;         // on the far end of the deck
    CHECK(DecideTransportFollow(in) == TransportFollowStep::Board);
    // No deck point at the bot's height and no walk under way: nothing to walk to, hold.
    in.botOnMasterDeck = false;
    in.deckPointFound = false;
    CHECK(DecideTransportFollow(in) == TransportFollowStep::Wait);
}

// Review of a56efce9f (medium): the master boards a docked boat and walks 20 yd along the deck while the bot is still at
// the gangway. The approach is measured from the boarding point, not the master: the bot walks on, and once the deck is
// under its feet it registers as a passenger, however far along the deck the master stands. The old 15 yd master gate
// said Wait here (a hold since ff828eb5f): the bot stood at the gangway and never boarded.
static void TestDockedBoatMasterFarAlongTheDeck()
{
    TransportFollowInput in = Base();
    in.masterAboard = true;
    in.sameTransport = false;
    in.distance2d = 20.0f;
    in.distance3d = 20.0f;         // the master, beyond the 15 yd board distance
    in.heightGap = 1.0f;
    in.deckPointFound = true;      // the gangway's deck point, 2 yd from the bot
    CHECK(DecideTransportFollow(in) == TransportFollowStep::Approach);
    // Mid-walk (no resample): the deck is at the bot's height, keep walking.
    in.deckPointFound = false;
    in.approachUnderWay = true;
    CHECK(DecideTransportFollow(in) == TransportFollowStep::Approach);
    // On the deck, the master still 20 yd away: board.
    in.approachUnderWay = false;
    in.botOnMasterDeck = true;
    CHECK(DecideTransportFollow(in) == TransportFollowStep::Board);
    in.distance3d = 40.0f;         // the far end of a zeppelin deck, still in sight
    in.distance2d = 40.0f;
    CHECK(DecideTransportFollow(in) == TransportFollowStep::Board);
}

// Review of 87349867f (medium): the deck under the feet is not enough to board. A platform with no collision model
// reports its origin height as the deck (the host's StandsOnDeck now refuses it), and the follow step asked only "on
// the deck?", so a bot at that height near a moving ship became a passenger at a large offset. Board now asks the
// ride's own window too: the platform at its stop and its origin within the ride's 30 yd board reach. Outside it the
// bot holds and boards once the window opens.
static void TestNoBoardOutsideTheWindow()
{
    TransportFollowInput closed;   // the defaults are closed: a moving platform, out of reach
    CHECK(!closed.platformStopped);
    CHECK(closed.distanceToPlatform > closed.maxBoardRange);

    TransportFollowInput in = Base();
    in.masterAboard = true;
    in.sameTransport = false;
    in.botOnMasterDeck = true;
    CHECK(DecideTransportFollow(in) == TransportFollowStep::Board);
    in.platformStopped = false;    // the ship left its dock
    CHECK(DecideTransportFollow(in) == TransportFollowStep::Wait);
    in.distanceToPlatform = 55.0f; // and the bot is 55 yd from its origin
    CHECK(DecideTransportFollow(in) == TransportFollowStep::Wait);
    in.platformStopped = true;     // docked, but still beyond the board reach
    CHECK(DecideTransportFollow(in) == TransportFollowStep::Wait);
    in.distanceToPlatform = 30.0f; // at the reach
    CHECK(DecideTransportFollow(in) == TransportFollowStep::Board);
    in.distanceToPlatform = 30.1f;
    CHECK(DecideTransportFollow(in) == TransportFollowStep::Wait);
}

// Review of 87349867f (low): the ~530-ray deck sample is reused only while nothing moved and it is fresh.
static void TestDeckSampleReuse()
{
    CHECK(DeckSampleReusable(true, 0, 0.0f, 0.0f));
    CHECK(DeckSampleReusable(true, 1999, 0.49f, 0.49f));
    CHECK(!DeckSampleReusable(false, 0, 0.0f, 0.0f));   // another platform
    CHECK(!DeckSampleReusable(true, 2000, 0.0f, 0.0f)); // stale
    CHECK(!DeckSampleReusable(true, 0, 0.5f, 0.0f));    // the bot moved
    CHECK(!DeckSampleReusable(true, 0, 0.0f, 0.5f));    // the platform moved (left its stop)
}

// The platform is beside the bot in 2D but high above (or deep below): the
// bot holds at the edge and never snaps across the shaft.
static void TestPlatformOutOfReach()
{
    // The sampler finds no deck point at the bot's height (the lift is above or below): hold.
    TransportFollowInput above = Base();
    above.masterAboard = true;
    above.sameTransport = false;
    above.distance2d = 6.0f;
    above.distance3d = 22.0f;
    above.heightGap = 22.0f;
    CHECK(DecideTransportFollow(above) == TransportFollowStep::Wait);
    // A walk already under way stops too: the deck is beyond reach in height.
    above.approachUnderWay = true;
    CHECK(DecideTransportFollow(above) == TransportFollowStep::Wait);

    TransportFollowInput below = above;
    below.distance3d = 40.0f;
    below.heightGap = 40.0f;
    CHECK(DecideTransportFollow(below) == TransportFollowStep::Wait);
}

// The board gate is inclusive: a platform exactly at the limit is still reachable.
static void TestBoardLimit()
{
    // The height gate of a walk under way is inclusive.
    TransportFollowInput atLimit = Base();
    atLimit.masterAboard = true;
    atLimit.sameTransport = false;
    atLimit.approachUnderWay = true;
    atLimit.heightGap = 15.0f;
    CHECK(DecideTransportFollow(atLimit) == TransportFollowStep::Approach);

    atLimit.heightGap = 15.1f;
    CHECK(DecideTransportFollow(atLimit) == TransportFollowStep::Wait);
}

// A master beyond sight never pulls the bot after it.
static void TestMasterOutOfSight()
{
    TransportFollowInput in = Base();
    in.masterAboard = true;
    in.sameTransport = false;
    in.deckPointFound = true;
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
    in.deckPointFound = true;
    CHECK(DecideTransportFollow(in) == TransportFollowStep::Approach);
    in.botOnMasterDeck = true;
    CHECK(DecideTransportFollow(in) == TransportFollowStep::Board);
    in.botOnMasterDeck = false;

    in.deckPointFound = false;     // the master's platform has no deck at the bot's height
    in.distance3d = 30.0f;
    in.heightGap = 30.0f;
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

// #577: the deck is off the navmesh, so the plan from the master to the bot is usually PATHFIND_INCOMPLETE; its end is
// the landing on the master's side and the one straight step to it is the leave. Only a failed/no-mesh plan, a one-point
// path, a landing beyond the ride's reach (the open shaft), or a landing off the master's or the deck's level holds the
// bot aboard.
static void TestExitLandingFromADeck()
{
    using ai::TransportFollowPolicy::ExitLandingUsable;
    CHECK(ExitLandingUsable(true, false, 5, 3.0f, 0.0f, 0.0f));    // incomplete from the deck: the landing it found
    CHECK(ExitLandingUsable(true, false, 2, 15.0f, 2.0f, -2.0f));  // at the ride's reach, 2 yd low (the live bottom exit)
    CHECK(!ExitLandingUsable(true, false, 2, 15.1f, 0.0f, 0.0f));  // beyond it: the shaft
    CHECK(!ExitLandingUsable(false, false, 5, 0.5f, 0.0f, 0.0f));  // no path calculated
    CHECK(!ExitLandingUsable(true, true, 5, 0.5f, 0.0f, 0.0f));    // PATHFIND_NOPATH / NOT_USING_PATH
    CHECK(!ExitLandingUsable(true, false, 1, 0.0f, 0.0f, 0.0f));   // MovebyPath needs two points
    // Live top exit: the mesa at 114.2 over a deck at 85.4, wall clock 0.4 s from a master at 85.4.
    CHECK(!ExitLandingUsable(true, false, 5, 2.0f, 28.8f, 28.8f));
    CHECK(!ExitLandingUsable(true, false, 5, 2.0f, 3.1f, 0.0f));   // above the master's own level
    CHECK(!ExitLandingUsable(true, false, 5, 2.0f, 0.0f, -3.1f));  // below the deck's
}

// #577: with no level landing, the master's own spot is the step when he is within the ride's reach
// and on the deck's level; off it (the mesa under his feet, the shaft) the bot holds aboard.
static void TestExitStepToMaster()
{
    using ai::TransportFollowPolicy::ExitStepToMasterUsable;
    CHECK(ExitStepToMasterUsable(3.0f, 0.0f));       // beside the deck, same level: his own spot
    CHECK(ExitStepToMasterUsable(15.0f, -2.0f));     // at the reach, 2 yd low
    CHECK(!ExitStepToMasterUsable(15.1f, 0.0f));     // out of reach
    CHECK(!ExitStepToMasterUsable(3.0f, 3.1f));      // he stands on the mesa: another floor
    CHECK(!ExitStepToMasterUsable(3.0f, -3.1f));     // or below the deck
}

// #577: the walk before a boarding step ends on the first floor at the deck's level on the line from
// the deck point toward the bot, never on the polygon below a deck over its trench or shaft. A fake map: the deck point
// (0, 0) at z 6.9 stands over a trench (floor -11.5) until x 6, where the station floor at 6.9 begins.
static void TestDeckEdgePoint()
{
    using ai::FindDeckEdgePoint;
    ai::DeckPoint edge;
    auto const trenchFloor = [](float x, float, float& floorZ)
    {
        floorZ = x < 6.0f ? -11.5f : 6.9f;
        return true;
    };
    CHECK(FindDeckEdgePoint(0.0f, 0.0f, 6.9f, 30.0f, 0.0f, 2.5f, trenchFloor, edge) &&
        std::fabs(edge.x - 6.0f) < 1.5f && std::fabs(edge.z - 6.9f) < 0.01f);
    // The bot already on the station floor at the deck edge: its own spot is the edge.
    CHECK(FindDeckEdgePoint(0.0f, 0.0f, 6.9f, 6.0f, 0.0f, 2.5f, trenchFloor, edge) && std::fabs(edge.x - 6.0f) < 0.01f);
    // A deck over open water with no pier in the line: no edge, the approach holds.
    auto const waterOnly = [](float, float, float& floorZ)
    {
        floorZ = -40.0f;
        return true;
    };
    CHECK(!FindDeckEdgePoint(0.0f, 0.0f, 5.4f, 30.0f, 0.0f, 2.5f, waterOnly, edge));
    // A floor 2 yd low is still the deck's level (the live bottom exit landed 2 yd low and passed).
    auto const lowFloor = [](float, float, float& floorZ)
    {
        floorZ = 4.4f;
        return true;
    };
    CHECK(FindDeckEdgePoint(0.0f, 0.0f, 5.4f, 20.0f, 0.0f, 2.5f, lowFloor, edge));
    // A ray miss is not the edge: the search skips it and takes the floor behind it.
    auto const holes = [](float x, float, float& floorZ)
    {
        if (x < 10.0f)
            return false;
        floorZ = 6.9f;
        return true;
    };
    CHECK(FindDeckEdgePoint(0.0f, 0.0f, 6.9f, 20.0f, 0.0f, 2.5f, holes, edge) && std::fabs(edge.x - 10.0f) < 1.5f);
}

// #577: a passenger at local z +4.4 / -3.39 on a deck whose own local z is 0.595 is off the deck; a
// passenger within the band, or on a hull whose deck is not at local z 0, is not.
static void TestPassengerOffDeck()
{
    using ai::TransportFollowPolicy::PassengerOffDeck;
    CHECK(!PassengerOffDeck(0.595f, 0.595f));
    CHECK(!PassengerOffDeck(2.9f, 0.595f));             // within the 2.5 yd band
    CHECK(PassengerOffDeck(4.995f, 0.595f));            // live +4.4 above the deck
    CHECK(PassengerOffDeck(-2.795f, 0.595f));           // live -3.39 below the deck
    CHECK(!PassengerOffDeck(-3.39f, -3.39f));           // a deck that is not at local z 0
    CHECK(PassengerOffDeck(0.0f, 4.0f));                // ... and the same offset measured from it
}

// #577 item 4: 30 yd on the same map is not "beside" when the bot is yards below the master (a lift landing under the
// deck): the placement must happen again.
static void TestBesideHirer()
{
    using ai::TransportFollowPolicy::BesideHirer;
    CHECK(BesideHirer(true, 5.0f, 0.0f));
    CHECK(BesideHirer(true, 30.0f, -3.0f));
    CHECK(!BesideHirer(true, 30.1f, 0.0f));             // out of the radius
    CHECK(!BesideHirer(true, 5.0f, 5.0f));              // 5 yd below: not beside
    CHECK(!BesideHirer(true, 5.0f, -3.01f));
    CHECK(!BesideHirer(false, 0.0f, 0.0f));             // another map
}

int main()
{
    TestNothingToDo();
    TestOtherMap();
    TestDockedBoatMasterFarAlongTheDeck();
    TestNoBoardOutsideTheWindow();
    TestDeckSampleReuse();
    TestBoardNear();
    TestPlatformOutOfReach();
    TestBoardLimit();
    TestMasterOutOfSight();
    TestLeave();
    TestNoLeaveOutOfSight();
    TestDifferentPlatforms();
    TestStaleTransport();
    TestNoLeaveToAFallingOrDistantMaster();
    TestExitLandingFromADeck();
    TestExitStepToMaster();
    TestDeckEdgePoint();
    TestPassengerOffDeck();
    TestBesideHirer();
    std::printf("transport_follow_policy: %d checks passed\n", checks);
    return 0;
}
