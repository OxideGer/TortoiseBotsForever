#pragma once

// PackSafeKillPolicy: pure rule for a melee DPS bot's kill target in a dungeon group (#954).
//
// A melee bot that picks a mob standing beside a pack nobody has pulled runs to it, and that run (or the fight at
// its end) wakes the pack: the next pull joins the first, which is how a stand turns into a wipe loop. The bot
// leaves such a mob alone (it takes another one, or waits by the tank, which holds what is on it).
//
// The rule is geometric: the straight walk from the bot to the mob is unsafe when it goes deeper into a live,
// unpulled pack's aggro reach (plus a small margin) than the bot already stands. A bot that already stands inside a
// reach is not stranded by it (only a walk that goes deeper is refused), and a mob within a few yards needs no walk
// at all. A pack the closest point of the walk is not in sight of (a wall between) is no pack: aggro needs sight.
// The packs come from the run's own pack read (RunnerPackReach, the same read the flee chase uses), the
// pulled test names the units of this fight. Design idea from Karrz's bots (kill focus and melee approach guard);
// the code is our own.

#include <cmath>
#include <cstdint>

#include "RunnerFinishPolicy.h"

namespace ai
{
    // Slack over a pack's aggro reach: the melee ring stands a few yards short of the mob and the walk is not
    // exactly straight.
    constexpr float kPackSafeMarginYd = 3.0f;
    // A mob this close needs no run: it is fought where the bot stands, whatever stands by it.
    constexpr float kPackSafeNoWalkYd = 6.0f;
    // How much deeper than its own start a walk must go to count (a bot already in a reach is not stranded).
    constexpr float kPackSafeDeeperYd = 2.0f;

    // The point of the segment (ax, ay, az)-(bx, by, bz) nearest to (px, py, pz), and its distance.
    inline float PackSafeSegmentClosest(float ax, float ay, float az, float bx, float by, float bz, float px,
        float py, float pz, float& cx, float& cy, float& cz)
    {
        float const dx = bx - ax, dy = by - ay, dz = bz - az;
        float const len2 = dx * dx + dy * dy + dz * dz;
        float t = len2 > 0.0f ? ((px - ax) * dx + (py - ay) * dy + (pz - az) * dz) / len2 : 0.0f;
        t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
        cx = ax + dx * t;
        cy = ay + dy * t;
        cz = az + dz * t;
        float const ex = cx - px, ey = cy - py, ez = cz - pz;
        return std::sqrt(ex * ex + ey * ey + ez * ez);
    }

    // Whether the walk is long enough to need the pack read at all (a mob within kPackSafeNoWalkYd is fought where
    // the bot stands).
    inline bool KillWalkNeedsPackRead(float bx, float by, float bz, float tx, float ty, float tz)
    {
        float const wx = tx - bx, wy = ty - by, wz = tz - bz;
        return wx * wx + wy * wy + wz * wz > kPackSafeNoWalkYd * kPackSafeNoWalkYd;
    }

    // Whether the walk from the bot (bx, by, bz) to the mob (tx, ty, tz) goes deeper into a live, unpulled pack's
    // aggro reach than the bot already stands. `targetGuid` is the mob itself (never a pack of its own);
    // `pulled(guid)` names a unit of this fight, which is not another pack's; `sees(pack, x, y, z)` says whether the
    // pack's unit has sight of the point (the walk's closest point to it): a pack behind a wall does not aggro.
    template <typename PackRange, typename PulledFn, typename SeesFn>
    inline bool KillWalkWakesPack(float bx, float by, float bz, float tx, float ty, float tz,
        std::uint64_t targetGuid, PackRange const& packs, PulledFn pulled, SeesFn sees,
        float marginYd = kPackSafeMarginYd)
    {
        if (!KillWalkNeedsPackRead(bx, by, bz, tx, ty, tz))
            return false;
        for (auto const& g : packs)
        {
            if (!g.guid || g.guid == targetGuid || pulled(g.guid))
                continue;
            float const reach = g.reachYd + marginYd;
            float cx = 0.0f, cy = 0.0f, cz = 0.0f;
            float const closest = PackSafeSegmentClosest(bx, by, bz, tx, ty, tz, g.x, g.y, g.z, cx, cy, cz);
            if (closest > reach)
                continue;
            float const sx = g.x - bx, sy = g.y - by, sz = g.z - bz;
            float const start = std::sqrt(sx * sx + sy * sy + sz * sz);
            if (closest + kPackSafeDeeperYd < start && sees(g, cx, cy, cz))
                return true;
        }
        return false;
    }
}
