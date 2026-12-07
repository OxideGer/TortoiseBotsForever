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

    // How long a runner the chase gave up on is passed over (the "unreachable targets" window the reach action uses).
    constexpr std::uint32_t kRunnerLiquidIgnoreMs = 60000;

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

    // Do not chase a runner (a unit fleeing at low health, feared or confused) into a damaging liquid. Any other target keeps the
    // chase: it comes to the party, or the party fights it where it stands.
    inline bool ShouldNotChaseRunnerIntoLiquid(bool runner, bool wayEntersDamagingLiquid)
    {
        return runner && wayEntersDamagingLiquid;
    }
}
