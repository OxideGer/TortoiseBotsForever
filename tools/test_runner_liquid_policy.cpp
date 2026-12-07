#include "../ai/playerbot/policy/combat/RunnerLiquidPolicy.h"

#include <cstdlib>
#include <iostream>

#define CHECK(x) do { \
    if (!(x)) { \
        std::cerr << "Assertion failed at line " << __LINE__ << ": " #x "\n"; \
        std::exit(1); \
    } \
} while (0)

using ai::ChaseEntersDamagingLiquid;
using ai::RunnerChaseVetoed;

// A damaging pool across x in [10, 30] (the rest is dry): Maraudon's step-28 pool in one dimension.
static bool Pool(float x, float, float) { return x >= 10.0f && x <= 30.0f; }

int main()
{
    std::cout << "Starting TortoiseBots runner-liquid tests...\n";

    // The chase stops at the edge: a runner standing in the pool, or a line that crosses it, is not followed.
    CHECK(ChaseEntersDamagingLiquid(0, 0, 0, 20, 0, 0, Pool));          // the runner is in the pool
    CHECK(ChaseEntersDamagingLiquid(0, 0, 0, 40, 0, 0, Pool));          // the line crosses it to dry ground on the far side
    CHECK(!ChaseEntersDamagingLiquid(0, 0, 0, 8, 0, 0, Pool));          // a runner on the near bank is chased
    CHECK(!ChaseEntersDamagingLiquid(40, 0, 0, 32, 0, 0, Pool));        // and one on the far bank, away from the pool
    // A bot already in the pool may walk out of it: the wet prefix is allowed, the dry end is the way out.
    CHECK(!ChaseEntersDamagingLiquid(20, 0, 0, 5, 0, 0, Pool));
    // ... but not deeper in, and not out and back in.
    CHECK(ChaseEntersDamagingLiquid(20, 0, 0, 25, 0, 0, Pool));
    CHECK(ChaseEntersDamagingLiquid(5, 0, 0, 5, 0, 0, [](float, float, float) { return true; }));
    std::cout << "  [PASS] a way into or through a damaging liquid is read, a wet start is the way out\n";

    // The line goes on past the runner: one on dry ground 2 yd short of the pool, fleeing towards it, is not chased.
    {
        float ex = 0, ey = 0;
        ai::RunnerLookAheadPoint(0, 0, 8, 0, ai::kRunnerLiquidLookAheadYd, ex, ey);
        CHECK(ex == 12.0f && ey == 0.0f);
        CHECK(!ChaseEntersDamagingLiquid(0, 0, 0, 8, 0, 0, Pool));                 // the runner's own spot is dry ...
        CHECK(ChaseEntersDamagingLiquid(0, 0, 0, ex, ey, 0, Pool));                // ... the look-ahead end is in the pool
        ai::RunnerLookAheadPoint(5, 5, 5, 5, ai::kRunnerLiquidLookAheadYd, ex, ey);
        CHECK(ex == 5.0f && ey == 5.0f);                                           // on top of it: its own spot
        std::cout << "  [PASS] the line reads past the runner\n";
    }

    // The liquid is read by the status BITS: IN_WATER or UNDER_WATER with OCEAN_FLOOR ORed in (a bot on a damaging pool's floor) is
    // still liquid; ABOVE_WATER only within a jump of the surface; nothing at status 0.
    CHECK(ai::LiquidPresentAt(0x04, 10.0f, 10.0f));
    CHECK(ai::LiquidPresentAt(0x04 | 0x10, 10.0f, 10.0f));                     // BEFORE (whole-status equality): dry
    CHECK(ai::LiquidPresentAt(0x08 | 0x10, 10.0f, 10.0f));
    CHECK(ai::LiquidPresentAt(0x02, 10.0f, 10.0f));
    CHECK(ai::LiquidPresentAt(0x01, 10.0f, 10.4f));                            // within the slack above the surface
    CHECK(!ai::LiquidPresentAt(0x01, 10.0f, 12.0f));                           // well above it
    CHECK(!ai::LiquidPresentAt(0x10, 10.0f, 10.0f));                           // OCEAN_FLOOR alone is no liquid at the point
    CHECK(!ai::LiquidPresentAt(0, 99.0f, 10.0f));
    std::cout << "  [PASS] the liquid is read by the status bits\n";

    // The runner's own spot is judged first: the bot and the runner both in the pool (x 10..30), the runner near the far shore and the
    // point 4 yd past it dry, was a wet prefix that ended on dry ground (BEFORE: chased).
    {
        float ex = 0, ey = 0;
        ai::RunnerLookAheadPoint(15, 0, 29, 0, ai::kRunnerLiquidLookAheadYd, ex, ey);
        CHECK(!ChaseEntersDamagingLiquid(15, 0, 0, ex, ey, 0, Pool));              // the look-ahead line alone: allowed prefix, dry end
        CHECK(RunnerChaseVetoed(15, 0, 0, 29, 0, 0, Pool));                        // the runner's own spot is in the pool: vetoed
        CHECK(RunnerChaseVetoed(0, 0, 0, 8, 0, 0, Pool));                          // dry spot, the look-ahead enters the pool: vetoed
        CHECK(!RunnerChaseVetoed(0, 0, 0, 4, 0, 0, Pool));                         // dry and 6 yd from the pool: chased
        CHECK(!RunnerChaseVetoed(20, 0, 0, 5, 0, 0, Pool));                        // bot in the pool, runner dry on the shore beyond: chased out
        std::cout << "  [PASS] the runner's own spot is judged first\n";
    }

    // Degenerate line: one point.
    CHECK(ChaseEntersDamagingLiquid(20, 0, 0, 20, 0, 0, Pool));
    CHECK(!ChaseEntersDamagingLiquid(0, 0, 0, 0, 0, 0, Pool));

    std::cout << "All TortoiseBots runner-liquid tests passed.\n";
    return 0;
}
