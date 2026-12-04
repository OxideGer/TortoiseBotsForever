// Standalone regression test for #846: the run's own holds never root a bot in a fight.
//
// Build and run:
//   g++ -std=c++17 -Wall -Wextra tools/test_run_hold_policy.cpp -o /tmp/test_run_hold_policy
//   /tmp/test_run_hold_policy

#include "../forever/src/host/run/TbRunHoldPure.h"

#include <cstdio>
#include <cstdlib>

using TortoiseBots::run::RunHoldLifted;

static int checks = 0;
#define CHECK(cond) do { \
    ++checks; \
    if (!(cond)) { \
        std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        std::exit(1); \
    } \
} while (0)

int main()
{
    // The run's hold lifts the moment the bot fights a mob on a party member.
    CHECK(RunHoldLifted(true, true, true));

    // A stay the PLAYER gave the bot is not a run hold: a fight never lifts it.
    CHECK(!RunHoldLifted(false, true, true));

    // Out of the fight the run's hold stands (the lead's stand between pulls).
    CHECK(!RunHoldLifted(true, false, true));

    // A fight with no mob on a party member is not the case the hold steps
    // aside for (a duel on the bot alone, an evading mob).
    CHECK(!RunHoldLifted(true, true, false));

    std::printf("ok: %d checks\n", checks);
    return 0;
}
