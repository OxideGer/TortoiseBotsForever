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
// anything, only within sight, and only a platform within reach in three
// dimensions is boarded - a lift or zeppelin far above or below the bot is
// waited for, never snapped onto.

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
        float boardDistance = 15.0f;
    };

    // Whether the planned way off a platform may be walked (review of 05d514bec, medium): the path was calculated, is a
    // complete navmesh path (not the straight fallback a failed path leaves), has at least two points, and ends within
    // kExitPathEndYd of the master. Otherwise the bot stays aboard.
    constexpr float kExitPathEndYd = 2.0f;
    inline bool ExitPathUsable(bool calculated, bool completePath, std::size_t points, float endToMasterYd)
    {
        return calculated && completePath && points >= 2 && endToMasterYd <= kExitPathEndYd;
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

        if (in.distance3d > in.boardDistance)
            return TransportFollowStep::Wait;
        // Only a bot that stands on the deck boards (review of 1139adb93, high 2): nearness to the master is no deck
        // under the feet (a master at the railing, a lift passing a landing).
        return in.botOnMasterDeck ? TransportFollowStep::Board : TransportFollowStep::Approach;
    }
}
