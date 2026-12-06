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
// - the leash: for the one fight the row's pullback from the stand opened (DungeonRun::StandLeashTick drops it at that
//   fight's end, with the lead bot off the stand, or with the lead bot dead), a member's walk toward a hostile that is
//   not attacking the party is held whenever it would take the member past the stand's leash. Ranged bots and healers
//   keep kStandPullHoldYd: they shoot from the stand, the pack comes to it. Melee keep the same until the fight has run
//   kStandPullComeMs (a unit that did not come by then will not), then they may step toward it, never past
//   kStandPullChaseYd of the stand; the tank's own target they always reach. A unit attacking a party member is always
//   reached, and with the tank dead or out of the fight nothing is held. A held walk is only not issued (other movement
//   goes on); a member past the leash is walked back to its edge. The tank is not leashed: it has to pick up what hits
//   the party.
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

    // The leash a run member's own AI reads (TortoiseBots::run::StandLeashOfMember). on: the member's run is in the fight
    // a stand-pull row's pullback from the stand opened; fightMs: how long that fight has run.
    struct StandPullLeash
    {
        bool on = false;
        float x = 0.0f, y = 0.0f, z = 0.0f;   // the stand
        std::uint32_t fightMs = 0;
    };

    // One walk the member's reach would make toward a hostile.
    struct StandPullReachFacts
    {
        bool melee = false;
        float bx = 0.0f, by = 0.0f, bz = 0.0f;   // the member
        float tx = 0.0f, ty = 0.0f, tz = 0.0f;   // its target
        float reachYd = 0.0f;                    // the spell range, or the melee reach
        bool targetHitsParty = false;            // the target's victim is a party member (or its pet)
        bool tanksTarget = false;                // the target is the tank's own victim
        bool tankFighting = false;               // the tank is alive and in the fight
    };

    enum class StandPullReach : std::uint8_t { Free, Hold, WalkBack };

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

    constexpr float kStandPullEdgeMarginYd = 1.0f; // a walk back ends this far inside the edge; past it by this, walk back

    // The member's reach toward a hostile under the leash.
    // Free: the reach walks as before. Not leashed, the tank dead or out of the fight, a target attacking the party, melee
    // on the tank's own target, a walk back toward the stand (the target nearer it than the member), inside the leash a
    // target it can hit from there (within the limit plus its reach of the stand: the pack comes to the stand), and melee
    // past kStandPullComeMs whatever the target's distance (the walk stops at the edge: the next reach is held there).
    // Hold: the reach issues no walk this tick (nothing is stopped: other movement goes on).
    // WalkBack: the member stands more than kStandPullEdgeMarginYd past the edge with its target farther out: it is
    // walked back to (wx, wy, wz), kStandPullEdgeMarginYd inside the edge on its line to the stand.
    inline StandPullReach StandPullLeashReach(StandPullLeash const& l, StandPullReachFacts const& r, float& wx, float& wy,
        float& wz)
    {
        if (!l.on || !r.tankFighting || r.targetHitsParty || (r.melee && r.tanksTarget))
            return StandPullReach::Free;
        float const limit = StandPullLeashLimitYd(l, r.melee);
        float const bot = StandPullLeashDistance(r.bx, r.by, r.bz, l.x, l.y, l.z);
        float const target = StandPullLeashDistance(r.tx, r.ty, r.tz, l.x, l.y, l.z);
        if (bot >= limit)
        {
            if (target < bot)
                return StandPullReach::Free;
            if (bot <= limit + kStandPullEdgeMarginYd)
                return StandPullReach::Hold;
            float const k = (limit - kStandPullEdgeMarginYd) / bot;
            wx = l.x + (r.bx - l.x) * k;
            wy = l.y + (r.by - l.y) * k;
            wz = l.z + (r.bz - l.z) * k;
            return StandPullReach::WalkBack;
        }
        if (r.melee && l.fightMs >= kStandPullComeMs)
            return StandPullReach::Free;
        return target > limit + r.reachYd ? StandPullReach::Hold : StandPullReach::Free;
    }
}
