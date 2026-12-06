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
// at all. The packs come from the run's own pack read (RunnerPackReach, the same read the flee chase uses), the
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

    // The shortest distance from (px, py, pz) to the segment (ax, ay, az)-(bx, by, bz).
    inline float PackSafeSegmentDistance(float ax, float ay, float az, float bx, float by, float bz, float px,
        float py, float pz)
    {
        float const dx = bx - ax, dy = by - ay, dz = bz - az;
        float const len2 = dx * dx + dy * dy + dz * dz;
        float t = len2 > 0.0f ? ((px - ax) * dx + (py - ay) * dy + (pz - az) * dz) / len2 : 0.0f;
        t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
        float const cx = ax + dx * t - px, cy = ay + dy * t - py, cz = az + dz * t - pz;
        return std::sqrt(cx * cx + cy * cy + cz * cz);
    }

    // Whether the walk from the bot (bx, by, bz) to the mob (tx, ty, tz) goes deeper into a live, unpulled pack's
    // aggro reach than the bot already stands. `targetGuid` is the mob itself (never a pack of its own);
    // `pulled(guid)` names a unit of this fight, which is not another pack's.
    template <typename PackRange, typename PulledFn>
    inline bool KillWalkWakesPack(float bx, float by, float bz, float tx, float ty, float tz,
        std::uint64_t targetGuid, PackRange const& packs, PulledFn pulled, float marginYd = kPackSafeMarginYd)
    {
        float const wx = tx - bx, wy = ty - by, wz = tz - bz;
        if (wx * wx + wy * wy + wz * wz <= kPackSafeNoWalkYd * kPackSafeNoWalkYd)
            return false;
        for (auto const& g : packs)
        {
            if (!g.guid || g.guid == targetGuid || pulled(g.guid))
                continue;
            float const reach = g.reachYd + marginYd;
            float const closest = PackSafeSegmentDistance(bx, by, bz, tx, ty, tz, g.x, g.y, g.z);
            if (closest > reach)
                continue;
            float const sx = g.x - bx, sy = g.y - by, sz = g.z - bz;
            float const start = std::sqrt(sx * sx + sy * sy + sz * sz);
            if (closest + kPackSafeDeeperYd < start)
                return true;
        }
        return false;
    }
}
