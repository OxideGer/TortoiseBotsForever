// g++ -std=c++20 -Iforever/src forever/tools/test_ext_flight.cpp && ./a.out
#include "host/ext/TbExtFlightPure.h"
#include "host/ext/TbExtOpenItemPure.h"

#include <cstdio>
#include <deque>
#include <string>

using namespace TortoiseBots::ext;

static int failed = 0;
static int checks = 0;
#define CHECK(x) do { ++checks; if (!(x)) { ++failed; std::printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

int main()
{
    using Path = std::deque<std::uint32_t>;
    using Route = std::vector<std::uint32_t>;
    CHECK(flight::RouteToFollow(Path{ 2, 4 }) == (Route{ 2, 4 }));
    CHECK(flight::RouteToFollow(Path{ 2, 4, 5, 12 }) == (Route{ 2, 4, 5, 12 }));
    CHECK(flight::RouteToFollow(Path{}).empty());
    CHECK(flight::RouteToFollow(Path{ 2 }).empty());
    CHECK(flight::RouteToFollow(Path{ 2, 0, 4 }).empty());
    CHECK(flight::RouteToFollow(Path{ 2, 2, 4 }).empty());

    CHECK(std::string(flight::CatchUpHeldByFlight(false, false)).empty());
    CHECK(std::string(flight::CatchUpHeldByFlight(false, true)) == "commander in flight");
    CHECK(std::string(flight::CatchUpHeldByFlight(true, false)) == "in flight");
    CHECK(std::string(flight::CatchUpHeldByFlight(true, true)) == "in flight");

    openitem::Facts clam;
    clam.owned = clam.hasLoot = clam.alive = true;
    clam.freeSlots = 1;
    CHECK(openitem::MayOpen(clam));
    auto refused = [&](auto change) { openitem::Facts facts = clam; change(facts); return !openitem::MayOpen(facts); };
    CHECK(refused([](openitem::Facts& f) { f.owned = false; }));
    CHECK(refused([](openitem::Facts& f) { f.hasLoot = false; }));
    CHECK(refused([](openitem::Facts& f) { f.locked = true; }));
    CHECK(refused([](openitem::Facts& f) { f.wrapped = true; }));
    CHECK(refused([](openitem::Facts& f) { f.alive = false; }));
    CHECK(refused([](openitem::Facts& f) { f.trading = true; }));
    CHECK(refused([](openitem::Facts& f) { f.freeSlots = 0; }));

    if (failed)
        std::printf("FAILED: %d of %d\n", failed, checks);
    else
        std::printf("OK: %d checks\n", checks);
    return failed != 0;
}
