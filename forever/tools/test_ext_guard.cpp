// g++ -std=c++20 -Iforever/src forever/tools/test_ext_guard.cpp && ./a.out   (MSVC: cl /std:c++20 /EHsc /I forever\src)
#include "host/ext/TbExtGuardPure.h"

#include <cstdio>

using TortoiseBots::ext::pure::MutationGuard;

static int failed = 0;
#define CHECK(x) do { if (!(x)) { ++failed; std::printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

int main()
{
    MutationGuard guard(1000);
    CHECK(guard.Admit(1, "buy bot 5 x1", 0));
    CHECK(!guard.Admit(1, "buy bot 5 x1", 999));
    CHECK(guard.Admit(1, "buy bot 5 x2", 10));
    CHECK(guard.Admit(2, "buy bot 5 x1", 10));
    CHECK(guard.Admit(1, "buy bot 5 x1", 1000));
    guard.Release(1, "buy bot 5 x1");
    CHECK(guard.Admit(1, "buy bot 5 x1", 1001));
    CHECK(guard.Admit(3, "x", 100000));
    CHECK(guard.Size() == 1);
    // "1|2x" and "12|x" are different requests: the separator keeps caller and request apart.
    CHECK(guard.Admit(1, "2x", 100000) && guard.Admit(12, "x", 100000));
    std::printf("%s\n", failed ? "FAILED" : "OK: 9 checks");
    return failed != 0;
}
