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
using ai::ShouldNotChaseRunnerIntoLiquid;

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

    // Only a runner is held back.
    CHECK(ShouldNotChaseRunnerIntoLiquid(true, true));
    CHECK(!ShouldNotChaseRunnerIntoLiquid(true, false));
    CHECK(!ShouldNotChaseRunnerIntoLiquid(false, true));
    std::cout << "  [PASS] only a runner is not chased\n";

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

    // Degenerate line: one point.
    CHECK(ChaseEntersDamagingLiquid(20, 0, 0, 20, 0, 0, Pool));
    CHECK(!ChaseEntersDamagingLiquid(0, 0, 0, 0, 0, 0, Pool));

    std::cout << "All TortoiseBots runner-liquid tests passed.\n";
    return 0;
}
