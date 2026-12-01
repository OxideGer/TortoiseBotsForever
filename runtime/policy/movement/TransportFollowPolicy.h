#pragma once

// Pure decision for the follow step when the master and the bot are not on the
// same moving platform (boat, zeppelin, tram, city lift). No core types, so
// tools/test_transport_follow_policy.cpp builds it standalone.
//
// ForeverCore carries a passenger through TransportBase (a ship or zeppelin, and
// the animated tram and lift game objects; never a vehicle seat). As the host
// ride seam does (host/TbHostTransport.cpp), the bot WALKS onto the platform to
// its master with ordinary movement, and is added as a passenger where it
// stands once beside the master; stepping off removes it as a passenger where
// it stands and it walks on. No teleport: every change of place goes out as a
// normal movement to the clients that see the bot (review of 666975d9f, high 2).
//
// The gates are the donor's: only a master on a different transport starts
// anything, only within sight, and only a platform within reach in three
// dimensions is boarded - a lift or zeppelin far above or below the bot is
// waited for, never snapped onto.

#include <cstdint>

namespace ai::TransportFollowPolicy
{
    enum class TransportFollowStep : std::uint8_t
    {
        None = 0,       // both on the same platform, or both on solid ground: ordinary following
        Board = 1,      // beside the master on its platform (stepOnDistance): become a passenger where it stands
        Leave = 2,      // the bot is aboard and the master stands on the ground in reach: step off and walk on
        Wait = 3,       // out of reach in 3D, or the master is falling: keep to ordinary following
        DetachStale = 4,// transport state with no transport behind it: clear it, never teleport
        Approach = 5    // the master's platform is in reach: walk to the master, board once beside it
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
        float distance3d = 0.0f;        // the platform gap: the bot's feet to the master's
        float boardDistance = 15.0f;
        float stepOnDistance = 3.0f;    // beside the master: the bot stands on its platform
    };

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

        if (in.distance3d <= in.stepOnDistance)
            return TransportFollowStep::Board;
        return in.distance3d <= in.boardDistance ? TransportFollowStep::Approach : TransportFollowStep::Wait;
    }
}
