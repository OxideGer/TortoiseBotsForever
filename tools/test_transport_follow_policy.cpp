// Standalone test for the follow-time transport decision
// (runtime/policy/movement/TransportFollowPolicy.h): walk onto the master's boat, zeppelin, tram or lift the way he
// walked, board beside his own spot, step off at a stop onto his own spot when it is ground under his feet and within
// reach (or off the stop itself when it stands over ground: the tram's station), wait for a moving platform or a
// platform out of reach, and drop stale transport state instead of freezing. A bot that still makes no headway after
// an exit is put on the master's own spot (ExitRecoveryDue). No deck point is sampled for the follow: the navmesh near
// a deck answers the wrong surface (the mesa above the Great Lift, the coast beside the Theramore pier, the floor under
// the tram).
//
// Build and run:
//   g++ -std=c++17 -Wall -Wextra tools/test_transport_follow_policy.cpp -o /tmp/test_transport_follow
//   /tmp/test_transport_follow

#include "../runtime/policy/movement/TransportFollowPolicy.h"
#include "../ai/playerbot/policy/travel/TransportWaitPolicy.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

using ai::TransportFollowPolicy::AtMasterSpot;
using ai::TransportFollowPolicy::DecideTransportFollow;
using ai::TransportFollowPolicy::DeckSampleReusable;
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
    in.levelGap = 0.0f;
    in.sightDistance = 60.0f;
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

// The master stands on a docked boat near the bot: the ordinary follow walks toward him (to the pier edge), and the
// straight step onto his spot happens once the bot is within reach and on his level. The bot becomes a passenger only
// when it stands on his deck or on his own spot after the step (no teleport, never by nearness alone).
static void TestBoardNear()
{
    TransportFollowInput in = Base();
    in.masterAboard = true;
    in.sameTransport = false;
    CHECK(DecideTransportFollow(in) == TransportFollowStep::Approach); // follow him at the pier
    CHECK(DecideTransportFollow(in) == TransportFollowStep::Approach); // ... and step when within 15 yd / 3 yd
    in.botOnMasterDeck = true;
    CHECK(DecideTransportFollow(in) == TransportFollowStep::Board);
    in.platformStopped = false;    // the ship leaves: hold, never board a moving deck
    CHECK(DecideTransportFollow(in) == TransportFollowStep::Wait);
    in.platformStopped = true;
    in.distance2d = 12.0f;         // the far end of the deck, still stopped
    CHECK(DecideTransportFollow(in) == TransportFollowStep::Board);
}

// The follow is not gated on the master's own distance: a master 20 yd along a docked deck does not strand the bot at
// the gangway. The bot follows normally to the edge, then steps onto his spot, and boards there.
static void TestDockedBoatMasterFarAlongTheDeck()
{
    TransportFollowInput in = Base();
    in.masterAboard = true;
    in.sameTransport = false;
    in.distance2d = 20.0f;
    in.levelGap = 1.0f;
    CHECK(DecideTransportFollow(in) == TransportFollowStep::Approach);
    in.distance2d = 40.0f;         // the far end of a zeppelin deck, still in sight
    CHECK(DecideTransportFollow(in) == TransportFollowStep::Approach);
    in.botOnMasterDeck = true;     // the deck is under its feet
    CHECK(DecideTransportFollow(in) == TransportFollowStep::Board);
}

// Review of 87349867f (medium): the deck under the feet is not enough to board. A platform with no collision model
// reports its origin height as the deck (the host's StandsOnDeck refuses it), so the follow step also boards a bot that
// stands on the master's own spot after the straight step. Boarding asks the ride's own window too: the platform at its
// stop and its origin within the ride's 30 yd board reach. Outside it the bot holds and boards once the window opens.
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

// The platform is beside the bot in 2D but high above (or deep below): the bot holds and never follows the master up
// or down a shaft. The gate is the ride's 15 yd board distance, inclusive.
static void TestPlatformOutOfReach()
{
    TransportFollowInput above = Base();
    above.masterAboard = true;
    above.sameTransport = false;
    above.distance2d = 6.0f;
    above.levelGap = 22.0f;        // the mesa above the Great Lift's top stop
    CHECK(DecideTransportFollow(above) == TransportFollowStep::Wait);

    above.levelGap = 15.0f;        // at the gate: follow him at the pier
    CHECK(DecideTransportFollow(above) == TransportFollowStep::Approach);
    above.levelGap = 15.1f;
    CHECK(DecideTransportFollow(above) == TransportFollowStep::Wait);

    TransportFollowInput below = above;
    below.levelGap = 40.0f;        // the shaft below its bottom stop
    CHECK(DecideTransportFollow(below) == TransportFollowStep::Wait);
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

// The master steps off onto solid ground: the bot steps off onto his own spot. The gates are the stop (never off a deck
// under way), his spot being the map's own ground (not the deck's position with his teleport pending), the one step's
// reach (15 yd 2D) and the bot's level (3 yd), all inclusive.
static void TestLeave()
{
    TransportFollowInput in = Base();
    in.botAboard = true;
    in.sameTransport = false;
    in.botPlatformStopped = true;
    in.masterGrounded = true;
    in.distance2d = 15.0f;
    in.levelGap = 3.0f;
    CHECK(DecideTransportFollow(in) == TransportFollowStep::Leave);

    // Live round 4, the Great Lift's top exit: the master's transport pointer is gone while the deck still carries his
    // position, so the static ground under him is the pit, not his level. Stepping there walked bots up the mesa.
    in.masterGrounded = false;
    CHECK(DecideTransportFollow(in) == TransportFollowStep::Wait);
    in.masterGrounded = true;

    // Live round 4, mid-shaft: the master left while the lift was under way. A passenger never walks off a moving deck.
    in.botPlatformStopped = false;
    CHECK(DecideTransportFollow(in) == TransportFollowStep::Wait);
    in.botPlatformStopped = true;

    in.distance2d = 15.1f;
    CHECK(DecideTransportFollow(in) == TransportFollowStep::Wait);
    in.distance2d = 5.0f;
    in.levelGap = 3.1f;
    CHECK(DecideTransportFollow(in) == TransportFollowStep::Wait);
}

// #577 (live round 4), the Deeprun Tram at Ironforge: the master left the car for the station 40-50 yd away, far beyond
// the step's reach. The stopped stop itself stands over the station floor, so the bot steps off where it stands and the
// ordinary follow walks the rest. A stop over water or a shaft (a boat's hull, a lift's deck) is never left this way.
static void TestLeaveHere()
{
    TransportFollowInput in = Base();
    in.botAboard = true;
    in.sameTransport = false;
    in.botPlatformStopped = true;
    in.distance2d = 45.0f;
    in.levelGap = 0.5f;
    in.masterGrounded = true;      // he walks the station floor already
    in.botStopOnGround = true;     // ... and the car stands over it
    CHECK(DecideTransportFollow(in) == TransportFollowStep::LeaveHere);

    // His own spot within the step wins: one step onto it, no separate stop exit.
    in.distance2d = 12.0f;
    CHECK(DecideTransportFollow(in) == TransportFollowStep::Leave);

    // Under way, or over nothing: wait. The next stop retries.
    in.distance2d = 45.0f;
    in.botPlatformStopped = false;
    CHECK(DecideTransportFollow(in) == TransportFollowStep::Wait);
    in.botPlatformStopped = true;
    in.botStopOnGround = false;
    CHECK(DecideTransportFollow(in) == TransportFollowStep::Wait);
}

// #577 (live round 4), the Great Lift's bottom stop: the bots held 4.6-8.2 yd under the deck, above the 3 yd step. One
// step climbs onto the master's own spot from there; farther above or below is another floor.
static void TestApproachStepFits()
{
    using ai::TransportFollowPolicy::ApproachStepFits;
    CHECK(ApproachStepFits(15.0f, 8.5f));
    CHECK(!ApproachStepFits(15.1f, 8.5f));
    CHECK(!ApproachStepFits(15.0f, 8.6f));

    TransportFollowInput in = Base();
    in.masterAboard = true;
    in.sameTransport = false;
    in.distance2d = 6.0f;
    in.levelGap = 8.2f;            // the live bottom boarding hold: one step climbs
    CHECK(DecideTransportFollow(in) == TransportFollowStep::Approach);
    CHECK(ApproachStepFits(in.distance2d, in.levelGap));
    in.levelGap = 8.6f;            // past the climb: the follow holds (the caller's ApproachStepFits)
    CHECK(DecideTransportFollow(in) == TransportFollowStep::Approach);
    CHECK(!ApproachStepFits(in.distance2d, in.levelGap));
    in.levelGap = 29.0f;           // the mesa over the top stop: never approached at all
    CHECK(DecideTransportFollow(in) == TransportFollowStep::Wait);
    in.levelGap = 1100.0f;         // the tram's car over its origin
    CHECK(DecideTransportFollow(in) == TransportFollowStep::Wait);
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

    in.platformStopped = false;    // the master's platform is under way
    CHECK(DecideTransportFollow(in) == TransportFollowStep::Wait);
    in.platformStopped = true;
    in.botPlatformStopped = false; // the bot's own platform is under way
    CHECK(DecideTransportFollow(in) == TransportFollowStep::Wait);
    in.botPlatformStopped = true;
    CHECK(DecideTransportFollow(in) == TransportFollowStep::Approach);
    in.levelGap = 30.0f;           // its deck is a shaft above or below
    CHECK(DecideTransportFollow(in) == TransportFollowStep::Wait);
}

// The master's own spot is the straight step's landing; only right on it does it count as the deck when the hull has
// no model to sample (a ship).
static void TestAtMasterSpot()
{
    CHECK(AtMasterSpot(0.0f, 0.0f));
    CHECK(AtMasterSpot(1.0f, 1.0f));
    CHECK(!AtMasterSpot(1.01f, 0.0f));
    CHECK(!AtMasterSpot(0.0f, 1.01f));
    CHECK(!AtMasterSpot(5.0f, 0.0f));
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
    in.botPlatformStopped = true;
    in.masterGrounded = true;
    in.masterFalling = true;
    CHECK(DecideTransportFollow(in) == TransportFollowStep::Wait);
    in.masterFalling = false;
    in.distance2d = 10.0f;
    in.levelGap = 80.0f;        // landed far below the zeppelin
    CHECK(DecideTransportFollow(in) == TransportFollowStep::Wait);
    in.levelGap = 2.0f;
    CHECK(DecideTransportFollow(in) == TransportFollowStep::Leave);
    in.distance2d = 15.1f;
    CHECK(DecideTransportFollow(in) == TransportFollowStep::Wait);
}

// #577 (live round 4), the post-exit backstop: a bot that makes no headway toward a master who stands on the ground is
// put on his own spot after 5 s without progress, at most once per 15 s. Headway (a yard closer) restarts the clock; an
// ineligible look (combat, a ride, the air) or a gap already closed restarts it too.
static void TestExitRecoveryDue()
{
    using ai::TransportFollowPolicy::ExitRecoveryDue;
    using ai::TransportFollowPolicy::ExitRecoveryWatch;
    using ai::TransportFollowPolicy::ResetExitRecovery;

    ExitRecoveryWatch watch;
    CHECK(!ExitRecoveryDue(watch, true, 10.0f, 1000));       // the first look starts the clock
    CHECK(!ExitRecoveryDue(watch, true, 10.0f, 5999));       // 4.999 s: not yet
    CHECK(ExitRecoveryDue(watch, true, 10.0f, 6000));        // 5 s without headway: put it on his spot
    CHECK(!ExitRecoveryDue(watch, true, 10.0f, 7000));       // the watch restarts...
    CHECK(!ExitRecoveryDue(watch, true, 10.0f, 11999));      // ... after 5 s, but the cooldown holds
    CHECK(!ExitRecoveryDue(watch, true, 10.0f, 12000));
    CHECK(!ExitRecoveryDue(watch, true, 10.0f, 20999));      // 15 s after the last one
    CHECK(ExitRecoveryDue(watch, true, 10.0f, 21000));

    ResetExitRecovery(watch);
    CHECK(!ExitRecoveryDue(watch, true, 20.0f, 30000));
    CHECK(!ExitRecoveryDue(watch, true, 18.5f, 34000));      // 1.5 yd closer: real headway, the clock restarts
    CHECK(!ExitRecoveryDue(watch, true, 18.5f, 38000));      // 4 s since it
    CHECK(ExitRecoveryDue(watch, true, 18.5f, 39000));       // 5 s, and the cooldown has long passed

    ResetExitRecovery(watch);
    CHECK(!ExitRecoveryDue(watch, false, 20.0f, 50000));     // ineligible: no clock
    CHECK(!ExitRecoveryDue(watch, true, 20.0f, 51000));      // the first eligible look starts it
    CHECK(!ExitRecoveryDue(watch, true, 20.0f, 55999));
    CHECK(ExitRecoveryDue(watch, true, 20.0f, 56000));

    ResetExitRecovery(watch);
    CHECK(!ExitRecoveryDue(watch, true, 3.0f, 60000));       // beside him: nothing to recover
    CHECK(!ExitRecoveryDue(watch, true, 30.0f, 61000));
    CHECK(!ExitRecoveryDue(watch, true, 30.0f, 66000));      // the previous block's cooldown still holds
    CHECK(ExitRecoveryDue(watch, true, 30.0f, 71000));       // 5 s without headway, 15 s after the last recovery
}

// #577: the ride's own walk before a boarding step ends on the first floor at the deck's level on the line from
// the deck point toward the bot, never on the polygon below a deck over its trench or shaft. A fake map: the deck point
// (0, 0) at z 6.9 stands over a trench (floor -11.5) until x 6, where the station floor at 6.9 begins. The follow no
// longer samples a point; the ride does.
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
    // A deck over open water with no pier in the line: no edge, the ride holds.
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
    TestMasterOutOfSight();
    TestLeave();
    TestLeaveHere();
    TestApproachStepFits();
    TestNoLeaveOutOfSight();
    TestDifferentPlatforms();
    TestAtMasterSpot();
    TestStaleTransport();
    TestNoLeaveToAFallingOrDistantMaster();
    TestExitRecoveryDue();
    TestDeckEdgePoint();
    TestPassengerOffDeck();
    TestBesideHirer();
    std::printf("transport_follow_policy: %d checks passed\n", checks);
    return 0;
}
