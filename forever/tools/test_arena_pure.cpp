// Standalone test of the #902 arena judge (forever/src/host/cmd/TbArenaPure.h):
//   g++ -std=c++17 -O1 -Wall -Wextra -I. forever/tools/test_arena_pure.cpp -o /tmp/test_arena_pure && /tmp/test_arena_pure
#include "forever/src/host/cmd/TbArenaPure.h"

#include <cstdio>
#include <cstring>

namespace ar = TortoiseBots::arena;

static int g_checks = 0, g_fail = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_fail; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

int main()
{
    // A fight in progress stays running.
    CHECK(ar::Judge(false, 1, 5000, 0) == ar::Outcome::Running);
    // The bot's death ends it, even with every spawn dead in the same update.
    CHECK(ar::Judge(true, 0, 5000, 0) == ar::Outcome::Died);
    CHECK(ar::Judge(true, 2, 5000, 0) == ar::Outcome::Died);
    // Every spawn dead: won.
    CHECK(ar::Judge(false, 0, 5000, 0) == ar::Outcome::Won);
    // The clock runs out with a spawn alive.
    CHECK(ar::Judge(false, 1, ar::kTimeoutMs, 0) == ar::Outcome::Timeout);
    CHECK(ar::Judge(false, 1, ar::kTimeoutMs - 1, 0) == ar::Outcome::Running);
    // No contact for the broke window: the bot ran or the spawns evaded.
    CHECK(ar::Judge(false, 1, 30000, ar::kBrokeMs) == ar::Outcome::Broke);
    CHECK(ar::Judge(false, 1, 30000, ar::kBrokeMs - 1) == ar::Outcome::Running);
    // A win beats the clock and the broke window.
    CHECK(ar::Judge(false, 0, ar::kTimeoutMs, ar::kBrokeMs) == ar::Outcome::Won);

    CHECK(std::strcmp(ar::OutcomeName(ar::Outcome::Won), "won") == 0);
    CHECK(std::strcmp(ar::OutcomeName(ar::Outcome::Broke), "broke") == 0);

    std::printf("%s: %d checks, %d failed\n", g_fail ? "FAIL" : "PASS", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
