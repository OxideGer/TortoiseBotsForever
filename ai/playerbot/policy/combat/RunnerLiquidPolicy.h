#pragma once

// #947 (mara-10, Maraudon leg 0 step 28): a unit running from the fight at low health (the core's flee for help) was chased
// by the tank into a damaging pool, and the party that followed it died there to the environment. A runner is not chased into
// a damaging liquid: the chase stops at the liquid's edge. The run's own liquid rule (TbRunLiquid.h SwimWaterOf: magma, dark
// water, or a liquid whose type record names a damage spell) is the read; the reach action asks it at every sample of the line
// from the bot to the runner.
//
// No core includes: the reach action passes the read as a callback, so the rule stays tested in
// tools/test_runner_liquid_policy.cpp.

#include <cmath>
#include <cstddef>
#include <cstdint>

namespace ai
{
    // The line is read at least this often (the run liquid rule's sampling, TbRunLiquid.h kSegmentSampleYd).
    constexpr float kRunnerLiquidSampleYd = 1.5f;

    // Whether a point is in a liquid, as the core's liquid status says it (ZLiquidStatus: ABOVE_WATER 0x01, WATER_WALK 0x02, IN_WATER 0x04,
    // UNDER_WATER 0x08, OCEAN_FLOOR 0x10): the BITS, whatever else is ORed in (the core ORs OCEAN_FLOOR into the status of a bot on a
    // pool's floor, so an equality test misses the floor of a damaging pool), or a point within a jump above the surface (the run
    // liquid rule's level slack, TbRunLiquid.h PointRefused). Status 0: no liquid.
    constexpr std::uint32_t kLiquidInBits = 0x02 | 0x04 | 0x08;
    constexpr float kLiquidLevelSlackYd = 0.6f;
    inline bool LiquidPresentAt(std::uint32_t status, float level, float z)
    {
        if (status == 0)
            return false;
        return (status & kLiquidInBits) != 0 || ((status & 0x01) != 0 && level + kLiquidLevelSlackYd >= z);
    }

    // How long a runner the chase gave up on is passed over (the "unreachable targets" window the reach action uses).
    constexpr std::uint32_t kRunnerLiquidIgnoreMs = 60000;

    // How far past the runner the line is read: the chase is only checked when the reach action runs, and the core's chase generator
    // follows a moving target between two checks, so a runner on dry ground at the shore that crosses into the pool during that wait
    // would carry the bot in with it. The runner flees away from the bot: the line goes on this far in the same direction.
    constexpr float kRunnerLiquidLookAheadYd = 4.0f;

    // The end of the line to read for a runner at (bx, by) chased from (ax, ay): the runner's own spot moved on, away from the bot,
    // by `lookAheadYd` (the horizontal direction; a bot on top of the runner reads the runner's spot).
    inline void RunnerLookAheadPoint(float ax, float ay, float bx, float by, float lookAheadYd, float& ex, float& ey)
    {
        float const dx = bx - ax, dy = by - ay;
        float const length = std::sqrt(dx * dx + dy * dy);
        if (length < 0.01f)
        {
            ex = bx;
            ey = by;
            return;
        }
        ex = bx + dx / length * lookAheadYd;
        ey = by + dy / length * lookAheadYd;
    }

    // Whether the way from a to b enters or ends in a damaging liquid. A bot that already stands in it may walk out of it: damaging
    // samples as ONE contiguous prefix from the start are allowed; a damaging sample after a dry one, or a damaging end, is the
    // refusal. `damagingAt(x, y, z)` answers the run liquid rule at a point.
    template <class Damaging>
    inline bool ChaseEntersDamagingLiquid(float ax, float ay, float az, float bx, float by, float bz, Damaging&& damagingAt)
    {
        float const dx = bx - ax, dy = by - ay, dz = bz - az;
        float const length = std::sqrt(dx * dx + dy * dy + dz * dz);
        std::size_t const steps = length > kRunnerLiquidSampleYd
            ? static_cast<std::size_t>(std::ceil(length / kRunnerLiquidSampleYd)) : 1;
        bool seenDry = false;
        bool lastWet = false;
        for (std::size_t i = 0; i <= steps; ++i)
        {
            float const t = static_cast<float>(i) / static_cast<float>(steps);
            bool const wet = damagingAt(ax + t * dx, ay + t * dy, az + t * dz);
            if (wet && seenDry)
                return true;
            if (!wet)
                seenDry = true;
            lastWet = wet;
        }
        return lastWet;
    }

    // Whether a runner at (bx, by, bz) chased from (ax, ay, az) is not to be chased: it stands in a damaging liquid itself (judged first,
    // at its own spot: a bot already in the pool and a runner in it near the far shore would otherwise read as a wet prefix that
    // ends on the dry ground past it), or the line from the bot to it, going on past it by kRunnerLiquidLookAheadYd, enters or ends
    // in one. `damagingAt(x, y, z)` answers the run liquid rule at a point.
    template <class Damaging>
    inline bool RunnerChaseVetoed(float ax, float ay, float az, float bx, float by, float bz, Damaging&& damagingAt)
    {
        if (damagingAt(bx, by, bz))
            return true;
        float ex = bx, ey = by;
        RunnerLookAheadPoint(ax, ay, bx, by, kRunnerLiquidLookAheadYd, ex, ey);
        return ChaseEntersDamagingLiquid(ax, ay, az, ex, ey, bz, damagingAt);
    }
}
