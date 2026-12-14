// g++ -std=c++20 -Iforever/src forever/tools/test_ext_limit.cpp && ./a.out   (MSVC: cl /std:c++20 /EHsc /I forever\src)
#include "host/ext/TbExtLimitPure.h"

#include <cstdio>

using TortoiseBots::ext::limit::Room;

static int failed = 0;
#define CHECK(x) do { if (!(x)) { ++failed; std::printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

int main()
{
    // off: every kind keeps its own limit, whatever the other one has
    CHECK(Room(39, 0, 39) == 39);
    CHECK(Room(4, 0, 0) == 4);
    // on: the other kind takes from the shared limit, the own limit still holds
    CHECK(Room(39, 39, 0) == 39);
    CHECK(Room(39, 39, 10) == 29);
    CHECK(Room(4, 39, 10) == 4);
    CHECK(Room(39, 39, 39) == 0);
    CHECK(Room(39, 39, 50) == 0);
    CHECK(Room(0, 39, 0) == 0);
    std::printf("%s\n", failed ? "FAILED" : "all limit checks passed");
    return failed != 0;
}
