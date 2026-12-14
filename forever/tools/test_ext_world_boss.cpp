// g++ -std=c++20 -Iforever/src forever/tools/test_ext_world_boss.cpp && ./a.out   (MSVC: cl /std:c++20 /EHsc /I forever\src)
#include "host/ext/TbExtWorldBossPure.h"

#include <cstdio>

using namespace TortoiseBots::ext::worldboss;

static int failed = 0;
static int checks = 0;
#define CHECK(x) do { ++checks; if (!(x)) { ++failed; std::printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

static Crew Fill(Crew crew, std::uint32_t size)
{
    while (crew.Size() < size)
        switch (NextRole(crew, size))
        {
            case Role::Tank: ++crew.tanks; break;
            case Role::Healer: ++crew.healers; break;
            case Role::Damage: ++crew.damage; break;
        }
    return crew;
}

int main()
{
    Crew const small = Fill({}, 5);
    CHECK(small.tanks == 1 && small.healers == 1 && small.damage == 3);
    Crew const full = Fill({}, 40);
    CHECK(full.tanks == 2 && full.healers == 8 && full.damage == 30);
    // a player who tanks or heals takes a slot of that role
    Crew const withTank = Fill({ 1, 0, 0 }, 10);
    CHECK(withTank.tanks == 2 && withTank.healers == 2 && withTank.damage == 6);
    Crew const manyHealers = Fill({ 0, 6, 0 }, 10);
    CHECK(manyHealers.tanks == 2 && manyHealers.healers == 6 && manyHealers.damage == 2);

    CHECK(SeatsToFill(1, 0, 20) == 20);
    CHECK(SeatsToFill(1, 0, 39) == 39);
    CHECK(SeatsToFill(30, 0, 39) == 10);
    CHECK(SeatsToFill(40, 5, 39) == 0);
    CHECK(SeatsToFill(45, 0, 39) == 0);
    CHECK(SeatsToFill(21, 20, 20) == 0);

    Facts facts;
    CHECK(Judge(facts, 1800) == End::None);
    facts.ageSeconds = 1800;
    CHECK(Judge(facts, 1800) == End::Timeout);
    // the kill is looted before the crew leaves, even past the time limit
    facts.bossAlive = false;
    CHECK(Judge(facts, 1800) == End::None);
    facts.deadSeconds = 90;
    CHECK(Judge(facts, 1800) == End::BossDead);
    facts = {};
    facts.callerNear = false;
    facts.bossFound = false;
    facts.awaySeconds = 179;
    CHECK(Judge(facts, 1800) == End::None);
    facts.awaySeconds = 180;
    CHECK(Judge(facts, 1800) == End::CallerLeft);
    facts.callerNear = true;
    CHECK(Judge(facts, 1800) == End::BossGone);

    std::printf("%d checks, %d failed\n", checks, failed);
    return failed != 0;
}
