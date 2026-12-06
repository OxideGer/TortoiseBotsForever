#pragma once
#include <cmath>
#include <cstdint>

// Pure policy for the party around a stand-pull row's stand (issue #945).
//
// A stand-pull row (kPlanFlagStandPull with the move row of its stand right before it) holds the party at the stand
// and pulls the pack from there, so the fight comes to the stairs and the room's other packs sleep. Scholomance
// 897h (2026-12-07, stand 216.9 48.0 above the Reliquary): the tank held the stand both times, but run A's mage walked
// 14 yd ahead into the room during the 6 s patrol hold and started the fight itself, and in run B, 4 s after the
// pullback, the priest, mage, rogue and hunter stood 20-25 yd inside the room (their range/sight approach walked them
// there) and woke the south cluster and the lane patroller: 8-9 units, four dead.
//
// Two rules, both bounded to the row and its stand:
// - the hold: while the row holds at its stand, every member stays within kStandPullHoldYd of it (the run walks the
//   one farthest out back), and the pull waits at most kStandPullGatherMs for that before it goes out anyway; the
//   pull's crowd control goes out only from a caster standing there (DungeonRun::StandPullMembersOut and the cc filter);
// - the leash: from the row's pullback on, a member's reach toward a hostile is held whenever it would take the member
//   past the stand's leash. Ranged bots and healers keep kStandPullHoldYd: they shoot from the stand, the pack comes to
//   it. Melee keep the same until the fight has run kStandPullComeMs (a unit that did not come by then will not), then
//   they may step toward it, never past kStandPullChaseYd of the stand. The tank is not leashed: it has to pick up what
//   hits the party, and the anchor of its pullback already brings it back to the stand.
//
// kStandPullChaseYd from the Scholomance geometry: the stand stands 22-25 yd from the room's four units, about 18 yd from
// the lane patroller's line (y 29-30) and 28-30 yd from the south cluster (240,30). 10 yd from the stand toward the room
// (227,47) still keeps 16-17 yd off the lane and 21 yd off the south cluster, outside the 18-20 yd a level-58-60 unit
// wakes at against the party's level 60; at 15 yd (232,46) the lane is 16 yd and the cluster 17 yd away, inside it.
namespace ai
{
    constexpr float kStandPullHoldYd = 6.0f;              // every member this close to the stand (ranged: the whole fight)
    constexpr float kStandPullChaseYd = 10.0f;            // melee toward a unit that did not come: never farther
    constexpr std::uint32_t kStandPullComeMs = 8000;      // the fight's time the pulled units have to come to the stand
    constexpr std::uint32_t kStandPullGatherMs = 10000;   // the pull waits at most this for the members to be at the stand

    // The leash a run member's own AI reads (TortoiseBots::run::StandLeashOfMember). on: the member's run is on a
    // stand-pull row whose pullback went out from the stand; fightMs: how long the party has been in this fight.
    struct StandPullLeash
    {
        bool on = false;
        float x = 0.0f, y = 0.0f, z = 0.0f;   // the stand
        std::uint32_t fightMs = 0;
    };

    inline float StandPullLeashDistance(float ax, float ay, float az, float bx, float by, float bz)
    {
        float const dx = ax - bx, dy = ay - by, dz = az - bz;
        return std::sqrt(dx * dx + dy * dy + dz * dz);
    }

    // How far from the stand the member may stand: kStandPullHoldYd, or kStandPullChaseYd for melee once the fight has
    // run kStandPullComeMs.
    inline float StandPullLeashLimitYd(StandPullLeash const& l, bool melee)
    {
        return melee && l.fightMs >= kStandPullComeMs ? kStandPullChaseYd : kStandPullHoldYd;
    }

    // Whether the leash holds a member's reach (its walk into range or sight) toward a hostile at (tx, ty, tz), the
    // member at (bx, by, bz), reachYd its reach (the spell range, or the melee reach). Inside the leash a reach goes
    // only toward a target it can hit from inside (within the limit plus its reach of the stand): the pack comes to the
    // stand. Melee past kStandPullComeMs step toward whatever did not come, whatever its distance. Either walk stops at
    // the leash's rim (the caller stops a walk under way once the member stands there). At or past the rim only a reach
    // toward a target nearer the stand than the member is let go (it walks the member back in).
    inline bool StandPullLeashHoldsReach(StandPullLeash const& l, bool melee, float bx, float by, float bz, float tx,
        float ty, float tz, float reachYd)
    {
        if (!l.on)
            return false;
        float const limit = StandPullLeashLimitYd(l, melee);
        float const bot = StandPullLeashDistance(bx, by, bz, l.x, l.y, l.z);
        float const target = StandPullLeashDistance(tx, ty, tz, l.x, l.y, l.z);
        if (bot >= limit)
            return target >= bot;
        if (melee && l.fightMs >= kStandPullComeMs)
            return false;
        return target > limit + reachYd;
    }
}
