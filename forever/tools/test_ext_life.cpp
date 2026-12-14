// g++ -std=c++20 -Iforever/src forever/tools/test_ext_life.cpp && ./a.out   (MSVC: cl /std:c++20 /EHsc /I forever\src)
#include "host/ext/TbExtLifePure.h"

#include <cstdio>

using namespace TortoiseBots::ext::life;

static int failed = 0;
static int checks = 0;
#define CHECK(x) do { ++checks; if (!(x)) { ++failed; std::printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

int main()
{
    Holders const nobody;

    // the player logs out: a free pool bot is released at once
    CHECK(ReleasesOnMasterLogout(true, true, nobody));
    CHECK(!ReleasesOnMasterLogout(false, true, nobody));
    // a bot that was never free (a console login) waits out the grace as before
    CHECK(!ReleasesOnMasterLogout(true, false, nobody));

    // a server that crashed kept the party: the bot leaves it before the player in it can become its master
    CHECK(LeavesStoredParty(true, false, true, nobody));
    CHECK(!LeavesStoredParty(false, false, true, nobody));
    CHECK(!LeavesStoredParty(true, true, true, nobody));
    CHECK(!LeavesStoredParty(true, false, false, nobody));

    // the engine cleared the master by itself
    CHECK(ReturnsWithoutMaster(true, false, false, false, nobody));
    CHECK(!ReturnsWithoutMaster(false, false, false, false, nobody));
    CHECK(!ReturnsWithoutMaster(true, true, false, false, nobody));
    CHECK(!ReturnsWithoutMaster(true, false, true, false, nobody));
    CHECK(!ReturnsWithoutMaster(true, false, false, true, nobody));

    // alts, hires, claimed guild bots, commanded bots, crews and quest buddies keep their own release paths
    Holders held[6];
    held[0].owned = true;
    held[1].hired = true;
    held[2].claimed = true;
    held[3].commanded = true;
    held[4].dungeonCrew = true;
    held[5].questBuddy = true;
    for (Holders const& holders : held)
    {
        CHECK(!ReleasesOnMasterLogout(true, true, holders));
        CHECK(!LeavesStoredParty(true, false, true, holders));
        CHECK(!ReturnsWithoutMaster(true, false, false, false, holders));
    }

    if (failed)
        std::printf("FAILED: %d of %d\n", failed, checks);
    else
        std::printf("OK: %d checks\n", checks);
    return failed != 0;
}
