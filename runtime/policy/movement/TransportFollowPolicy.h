#pragma once

// Pure decision for the follow step when the master and the bot are not on the
// same moving platform (boat, zeppelin, tram, city lift). No core types, so
// tools/test_transport_follow_policy.cpp builds it standalone.
//
// ForeverCore carries a passenger through TransportBase (a ship or zeppelin, and
// the animated tram and lift game objects; never a vehicle seat). The follow does
// what a player does: it walks where the master walked. A deck is off the navmesh,
// so a navmesh answer near a deck snaps to the wrong surface (the mesa above the
// Great Lift, the coast beside the Theramore pier, the floor under the tram), and
// no such point is ever a target. Instead:
//
// - Boarding: while the master's platform stands at its stop, the bot follows him
//   normally until it stands within reach and on his level; then one straight step
//   onto his own world position (his deck point) and the existing board seam makes
//   it a passenger. A moving platform is never walked toward (a lift or ship under
//   way holds the bot), and a platform far above or below the bot is waited for.
// - Leaving: at a stop, and only onto ground that is really there: the master
//   stands off the platform on the map's own ground (not still over the deck with
//   a teleport pending) within reach and on the bot's level, or the stop has its
//   own exit onto ground beside it (the tram's station floor beyond its trench)
//   far from him. Never while the platform is under way: the bot rides to the
//   next stop and leaves there. After an exit a bot that makes no headway toward
//   the master is put on his own spot once he is on the ground (see
//   ExitRecoveryDue).
//
// The gates are the donor's: only a master on a different transport starts
// anything, only within sight, and a vehicle seat is not a deck.

#include <cmath>
#include <cstddef>
#include <cstdint>

namespace ai::TransportFollowPolicy
{
    enum class TransportFollowStep : std::uint8_t
    {
        None = 0,       // both on the same platform, or both on solid ground: ordinary following
        Board = 1,      // the bot stands on the master's deck (or at his spot): become a passenger where it stands
        Leave = 2,      // the bot is aboard and the master stands off it in reach and on its level: step off and walk on
        Wait = 3,       // out of reach, a moving platform, or the master is falling: hold and retry
        DetachStale = 4,// transport state with no transport behind it: clear it, never teleport
        Approach = 5,   // the master's platform is stopped and on the bot's level: follow him, then step onto his spot
        LeaveHere = 6   // the bot's own stop stands over solid ground and the master is out of reach: step off where it stands
    };

    // How far the one straight step reaches, and how level with the bot the master must be for it: on a deck, at a
    // station floor or on a pier. A landing beyond this is another floor (the mesa above the lift's top stop, the shaft
    // below its bottom one), never a step.
    constexpr float kFollowStepReachYd = 15.0f;
    constexpr float kFollowStepLevelYd = 3.0f;
    // The straight step lands on the master's own world position. A hull with no collision model to sample a deck from
    // (a ship or zeppelin) has no other way to answer "the bot stands on the deck": standing where he stands is it.
    constexpr float kAtMasterSpotYd = 1.0f;
    constexpr float kAtMasterSpotLevelYd = 1.0f;
    // The master's spot is ground the bot can walk on only when it is the map's own ground within this band of his feet.
    // A master whose transport pointer is already gone while the lift or tram still carries his position (a teleport
    // whose acknowledgement has not landed) is over the deck or the shaft: the static height under him is far below.
    constexpr float kMasterGroundLevelYd = 2.5f;
    // A stop's own exit: the station floor beside the stopped deck may lie this far below its level (the tram's car
    // over its track trench). The lift's bottom deck stands 5.5 yd over the pit and its top deck over the whole shaft:
    // refused. The exit is looked for on the line from the bot toward the master (never under the deck itself: the live
    // round-4 step-off landed in the tram's trench), at most kStopExitSearchYd away.
    constexpr float kStopExitGroundYd = 3.5f;
    constexpr float kStopExitSearchYd = 20.0f;
    // A bot below a stopped deck within one step's 2D reach climbs onto the master's spot: the Great Lift's bottom
    // stop is boarded from the pit floor 4.6-8.2 yd under the deck (the live bottoms hold there).
    constexpr float kBoardStepClimbYd = 8.5f;

    // After a platform exit the bot can stand on the wrong surface (the mesa above the lift, the floor under the
    // tram). For this long after either side was last a passenger it watches its gap to the master; no headway for
    // kExitRecoveryStuckMs while the master stands on the ground puts it on his own spot, at most once per
    // kExitRecoveryCooldownMs.
    constexpr std::uint32_t kExitRecoveryWindowMs = 60000;
    constexpr std::uint32_t kExitRecoveryStuckMs = 5000;
    constexpr std::uint32_t kExitRecoveryCooldownMs = 15000;
    constexpr float kExitRecoveryGapYd = 3.0f;
    constexpr float kExitRecoveryProgressYd = 1.0f;

    struct TransportFollowInput
    {
        bool sameMap = true;
        bool botAboard = false;         // the bot stands on a moving platform
        bool masterAboard = false;      // the master stands on a moving platform
        bool sameTransport = true;      // both on the same platform, or both on none
        bool botStaleTransport = false; // transport movement state left behind with no transport pointer
        bool masterFalling = false;     // the master is in the air (jumped off a deck, dropped down a shaft)
        // The master's feet stand on the map's own ground (the host seam's static-height check), not on or over a deck.
        bool masterGrounded = false;
        // The stopped platform's own exit: the map's own ground at the bot's level within a short walk toward the master
        // (the tram's station floor beside the car), the host seam's edge search.
        bool botStopOnGround = false;
        float distance2d = 0.0f;        // the bot's feet to the master's (exact, no combat reach)
        float levelGap = 0.0f;          // |bot z - master z|
        float sightDistance = 60.0f;
        bool botOnMasterDeck = false;   // the deck surface of the master's platform is under the bot's feet, or the bot
                                        // stands on the master's own spot (the step's landing)
        // The ride's own boarding window (TransportWaitPolicy DecideTransportWait): a bot on the deck becomes a
        // passenger only while the platform stands at its stop and within the ride's board reach of its origin.
        // Defaults are closed: a moving platform, out of reach.
        bool platformStopped = false;   // the master's platform stands at its stop (FindByGuid(...).stopped)
        float distanceToPlatform = 1.0e9f; // 2D from the bot to the platform's origin
        float maxBoardRange = 30.0f;    // the ride's kMaxBoardReachYd
        float boardDistance = 15.0f;    // a platform farther above or below than this is waited for, never chased
        // A bot that is itself a passenger of another platform must not walk off it while that platform moves.
        bool botPlatformStopped = true;
    };

    // Whether a bot that stands on the master's deck may become a passenger now: the ride's boarding window.
    inline bool BoardingWindowOpen(TransportFollowInput const& in)
    {
        return in.platformStopped && in.distanceToPlatform <= in.maxBoardRange;
    }

    // Whether the Approach's one straight step fits: within 2D reach and no further from the master's level than a
    // step onto a stopped deck climbs (the pit under the Great Lift's bottom stop). The target is his own spot, so the
    // step never crosses a shaft from far above or below.
    inline bool ApproachStepFits(float distance2d, float levelGap)
    {
        return distance2d <= kFollowStepReachYd && levelGap <= kBoardStepClimbYd;
    }

    // The post-exit watch: no headway toward the master for kExitRecoveryStuckMs while aside from him.
    struct ExitRecoveryWatch
    {
        float bestGap = -1.0f;          // the smallest gap seen since the last progress
        std::uint32_t progressMs = 0;   // when the gap last shrank by kExitRecoveryProgressYd
        std::uint32_t lastMs = 0;       // the last recovery (the cooldown)
    };

    inline void ResetExitRecovery(ExitRecoveryWatch& watch)
    {
        watch.bestGap = -1.0f;
        watch.progressMs = 0;
    }

    // One look. `eligible`: the master stands on the map's own ground and nothing else owns either side's movement
    // (the caller's brakes). Returns true when the bot is to be put on the master's own spot now.
    inline bool ExitRecoveryDue(ExitRecoveryWatch& watch, bool eligible, float gap, std::uint32_t nowMs)
    {
        if (!eligible || gap <= kExitRecoveryGapYd)
        {
            ResetExitRecovery(watch);
            return false;
        }
        if (watch.bestGap < 0.0f || gap < watch.bestGap - kExitRecoveryProgressYd)
        {
            watch.bestGap = gap;
            watch.progressMs = nowMs;
            return false;
        }
        if (watch.progressMs == 0 || nowMs - watch.progressMs < kExitRecoveryStuckMs)
            return false;
        if (watch.lastMs != 0 && nowMs - watch.lastMs < kExitRecoveryCooldownMs)
            return false;
        watch.lastMs = nowMs;
        ResetExitRecovery(watch);
        return true;
    }

    // Whether the bot stands on the master's own spot: the straight step lands exactly there, so this is the deck point
    // even on a hull whose deck cannot be sampled.
    inline bool AtMasterSpot(float distance2d, float levelGap)
    {
        return distance2d <= kAtMasterSpotYd && levelGap <= kAtMasterSpotLevelYd;
    }

    // #577 review of 87349867f (low): the deck sampler (~530 ray casts) is reused for one bot while neither the bot nor
    // the platform moved past kDeckSampleMoveYd and the sample is younger than kDeckSampleReuseMs. A moving platform or
    // a walking bot samples again. The ride errand samples a deck point this way; the follow step does not sample one.
    constexpr float kDeckSampleMoveYd = 0.5f;
    constexpr std::uint32_t kDeckSampleReuseMs = 2000;
    inline bool DeckSampleReusable(bool samePlatform, std::uint32_t ageMs, float botMovedYd, float platformMovedYd)
    {
        return samePlatform && ageMs < kDeckSampleReuseMs && botMovedYd < kDeckSampleMoveYd &&
            platformMovedYd < kDeckSampleMoveYd;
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
            // Step off only at a stop: a passenger never walks off a deck under way, it rides to the next one.
            if (in.masterFalling || !in.botPlatformStopped)
                return TransportFollowStep::Wait;
            // Onto the master's own spot only when he stands on the ground there: within the one step's reach and on
            // the bot's level (the mesa above the lift's top stop and the shaft below its bottom one are another floor),
            // and not while his position is still the deck's with a teleport pending.
            if (in.masterGrounded && in.distance2d <= kFollowStepReachYd && in.levelGap <= kFollowStepLevelYd)
                return TransportFollowStep::Leave;
            // The master is out of the step's reach (or still over the deck), but this stop has an exit of its own onto
            // solid ground beside it: step off there and let ordinary following walk the rest.
            if (in.botStopOnGround)
                return TransportFollowStep::LeaveHere;
            return TransportFollowStep::Wait;
        }

        // Only a bot that stands on the deck (or on the master's own spot after the step) boards (review of 1139adb93,
        // high 2), and only inside the ride's boarding window (review of 87349867f, medium).
        if (in.botOnMasterDeck)
            return BoardingWindowOpen(in) ? TransportFollowStep::Board : TransportFollowStep::Wait;
        // A bot that is itself a passenger of another platform never walks off it while that platform moves.
        if (in.botAboard && !in.botPlatformStopped)
            return TransportFollowStep::Wait;
        // Never walk while the platform moves (a lift leaving its stop, a departing ship): hold and retry at the stop.
        if (!in.platformStopped)
            return TransportFollowStep::Wait;
        // A platform far above or below the bot has no step from here: wait for the stop that brings its deck to the
        // bot's level instead of following the master up or down a shaft.
        if (in.levelGap > in.boardDistance)
            return TransportFollowStep::Wait;
        // Follow the master normally until within the step's reach, then step onto where he stands.
        return TransportFollowStep::Approach;
    }
}
