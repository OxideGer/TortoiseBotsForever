#pragma once

// Pure decision for the follow step when the master and the bot are not on the
// same moving platform (boat, zeppelin, tram, city lift). No core types, so
// tools/test_transport_follow_policy.cpp builds it standalone.
//
// ForeverCore carries a passenger through TransportBase (a ship or zeppelin, and
// the animated tram and lift game objects; never a vehicle seat). With the host
// ride seam's own deck rules (host/TbHostTransport.cpp ApproachDeck, StandsOnDeck)
// the bot WALKS onto the master's platform deck, and is added as a passenger
// where it stands once the deck surface is under its feet; stepping off removes
// it where it stands. No teleport, and the core's transport enter and exit
// movement tells the clients that see the bot (reviews of 666975d9f and 1139adb93).
//
// The gates are the donor's: only a master on a different transport starts
// anything, only within sight, and only a platform with a deck at the bot's own
// height is approached - a lift or zeppelin far above or below the bot is
// waited for, never snapped onto. The step off (#577) asks for a master on the
// ground within reach in three dimensions, then plans from the master's side:
// the deck is off the navmesh, so the incomplete answer's nearest walkable
// landing is the one straight step off, and ordinary following takes over.

#include <cmath>
#include <cstddef>
#include <cstdint>

namespace ai::TransportFollowPolicy
{
    enum class TransportFollowStep : std::uint8_t
    {
        None = 0,       // both on the same platform, or both on solid ground: ordinary following
        Board = 1,      // the bot stands on the master's platform deck: become a passenger where it stands
        Leave = 2,      // the bot is aboard and the master stands on the ground in reach: step off and walk on
        Wait = 3,       // out of reach in 3D, or the master is falling: keep to ordinary following
        DetachStale = 4,// transport state with no transport behind it: clear it, never teleport
        Approach = 5    // the master's platform is in reach: walk onto its deck, board once standing on it
    };

    struct TransportFollowInput
    {
        bool sameMap = true;
        bool botAboard = false;         // the bot stands on a moving platform
        bool masterAboard = false;      // the master stands on a moving platform
        bool sameTransport = true;      // both on the same platform, or both on none
        bool botStaleTransport = false; // transport movement state left behind with no transport pointer
        bool masterFalling = false;     // the master is in the air (jumped off a deck, dropped down a shaft)
        float distance2d = 0.0f;
        float sightDistance = 60.0f;
        float distance3d = 0.0f;        // the platform gap: the bot's feet to the master's (exact, no combat reach)
        bool botOnMasterDeck = false;   // the deck surface of the master's platform is under the bot's feet
        // The boarding side (review of a56efce9f, medium): measured from the platform, not from the master, so a master
        // walking 20 yd along a docked deck does not strand the bot at the gangway.
        bool deckPointFound = false;    // the ride's sampler found a deck point of the master's platform at the bot's
                                        // own height (2.5 yd band): a stopped lift far above or below has none
        bool approachUnderWay = false;  // the bot is already walking (the sampler is not rerun mid-walk)
        float heightGap = 0.0f;         // |bot z - master z|: the vertical guard for a walk under way
        float boardDistance = 15.0f;
        // The ride's own boarding window (TransportWaitPolicy DecideTransportWait, review of 87349867f, medium): a bot
        // on the deck becomes a passenger only while the platform stands at its stop and within the ride's board reach
        // of its origin. Defaults are closed: a moving platform, out of reach.
        bool platformStopped = false;   // the master's platform stands at its stop (FindByGuid(...).stopped)
        float distanceToPlatform = 1.0e9f; // 2D from the bot to the platform's origin
        float maxBoardRange = 30.0f;    // the ride's kMaxBoardReachYd
    };

    // Whether a bot that stands on the master's deck may become a passenger now: the ride's boarding window.
    inline bool BoardingWindowOpen(TransportFollowInput const& in)
    {
        return in.platformStopped && in.distanceToPlatform <= in.maxBoardRange;
    }

    // #577 review of 87349867f (low): the deck sampler (~530 ray casts) is reused for one bot while neither the bot nor
    // the platform moved past kDeckSampleMoveYd and the sample is younger than kDeckSampleReuseMs. A moving platform or
    // a walking bot samples again.
    constexpr float kDeckSampleMoveYd = 0.5f;
    constexpr std::uint32_t kDeckSampleReuseMs = 2000;
    inline bool DeckSampleReusable(bool samePlatform, std::uint32_t ageMs, float botMovedYd, float platformMovedYd)
    {
        return samePlatform && ageMs < kDeckSampleReuseMs && botMovedYd < kDeckSampleMoveYd &&
            platformMovedYd < kDeckSampleMoveYd;
    }

    // Whether the planned way off a platform may be walked (#577). The deck is not on the navmesh, so the plan from the
    // deck is normally PATHFIND_INCOMPLETE: its answer is the nearest walkable point on the master's side (a dock edge
    // or a landing), and that one straight step is the `Leave`. A path is usable when it was calculated, is not a
    // no-path/not-on-mesh answer, has at least two points (MovebyPath overwrites point 0 with the bot's position), and
    // the landing is within kExitLandingReachYd, the same reach the ride boards from; anything farther is the shaft.
    // #577: the landing also needs a level check. The incomplete answer can end on the mesa 29 yd above
    // the lift's top stop (live: landed at z 114.2-114.4 on a deck at 85.4) or 2 yd below the bottom one; walking it
    // climbs off the deck onto another floor. A landing on the master's own level and on the deck's is that one step.
    constexpr float kExitLandingReachYd = 15.0f;
    constexpr float kExitLandingLevelYd = 3.0f;
    inline bool ExitLandingUsable(bool calculated, bool noPath, std::size_t points, float landingYd,
                                  float landingFromMasterZ, float landingFromDeckZ)
    {
        return calculated && !noPath && points >= 2 && landingYd <= kExitLandingReachYd &&
            std::fabs(landingFromMasterZ) <= kExitLandingLevelYd && std::fabs(landingFromDeckZ) <= kExitLandingLevelYd;
    }

    // #577: no landing on the master's side is off the deck's level (the mesa above the lift's top
    // stop, the floor below its bottom one); the straight step is then the master's own spot, provided he stands within
    // the ride's reach of the deck and on its level. Otherwise the bot holds aboard and the next tick retries.
    inline bool ExitStepToMasterUsable(float masterDist2d, float masterFromDeckZ,
                                       float reachYd = kExitLandingReachYd, float levelYd = kExitLandingLevelYd)
    {
        return masterDist2d <= reachYd && std::fabs(masterFromDeckZ) <= levelYd;
    }

    // #577: a passenger whose local offset lies off its platform's deck (a catch-up teleport that
    // landed while the platform moved: +4.4 / -3.39 yd on the Deeprun Tram lift) is stuck cargo: it can neither board
    // nor step off. Measured as a delta from the deck's own local z in the platform's frame, so hulls whose deck is not
    // at local z 0 are not flagged. Pure.
    inline bool PassengerOffDeck(float localZ, float deckLocalZ, float band = 2.5f)
    {
        return std::fabs(localZ - deckLocalZ) > band;
    }

    // #577 item 4: "already beside the master" for the hire's landing. A 30 yd radius alone swallowed a started
    // `.bot summon` / hire placement when the bot stood 5 yd below the master on a lift landing: same map and within
    // 30 yd, but a z gap the follow can never walk. A large z gap is not beside, so the placement happens again.
    inline bool BesideHirer(bool sameMap, float distanceYd, float zDiffYd,
                            float maxDistanceYd = 30.0f, float maxZDiffYd = 3.0f)
    {
        return sameMap && distanceYd <= maxDistanceYd && std::fabs(zDiffYd) <= maxZDiffYd;
    }

    inline TransportFollowStep DecideTransportFollow(TransportFollowInput const& in)
    {
        if (!in.sameMap)
            return TransportFollowStep::None;
        if (in.botStaleTransport)
            return TransportFollowStep::DetachStale;
        if (in.sameTransport)
            return TransportFollowStep::None;

        // A master out of sight is the host catch-up's job, or nobody's: never
        // start a boarding or a step-off across that distance.
        if (in.distance2d > in.sightDistance)
            return TransportFollowStep::None;

        if (!in.masterAboard)
        {
            if (!in.botAboard)
                return TransportFollowStep::None;
            // Step off only onto ground the master stands on: not while it falls (a jump off a zeppelin), and not to
            // a master far below or above the deck (review of 666975d9f, medium).
            if (in.masterFalling || in.distance3d > in.boardDistance)
                return TransportFollowStep::Wait;
            return TransportFollowStep::Leave;
        }

        // Only a bot that stands on the deck boards (review of 1139adb93, high 2): nearness to the master is no deck
        // under the feet (a master at the railing, a lift passing a landing). Standing on it is enough, wherever on the
        // deck the master is (review of a56efce9f: the master-distance gate came first and kept a bot on the deck from
        // registering).
        // Not outside the ride's boarding window (review of 87349867f, medium): a platform under way, or a bot far from
        // its origin, would make a passenger at a large offset. The bot holds there and boards once the window opens.
        if (in.botOnMasterDeck)
            return BoardingWindowOpen(in) ? TransportFollowStep::Board : TransportFollowStep::Wait;
        // The approach is judged by the platform's boarding point, not by the master: a deck point at the bot's own
        // height is reachable however far along the deck the master stands (the stopped-platform guard is the
        // approach's own boarding window, TbHostTransport.cpp ApproachDeck). A walk under way keeps going while the
        // master's deck is within reach in height; a lift far above or below, with no deck point at the bot's height,
        // is waited for.
        if (in.deckPointFound)
            return TransportFollowStep::Approach;
        if (in.approachUnderWay && in.heightGap <= in.boardDistance)
            return TransportFollowStep::Approach;
        return TransportFollowStep::Wait;
    }
}
