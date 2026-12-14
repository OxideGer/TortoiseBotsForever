// The rules of `.bot worldboss`: which role the next called bot plays and when a call is over. Core-free:
// forever/tools/test_ext_world_boss.cpp runs them standalone.
#pragma once

#include <cstdint>

namespace TortoiseBots::ext::worldboss
{
struct Crew
{
    std::uint32_t tanks = 0;
    std::uint32_t healers = 0;
    std::uint32_t damage = 0;

    constexpr std::uint32_t Size() const { return tanks + healers + damage; }
};

enum class Role : std::uint8_t { Tank, Healer, Damage };

// What the raid lacks most for `size` seats: two tanks from ten seats on (a boss with a stacking debuff needs the second one),
// one healer for every five seats, damage for the rest. The players already there count.
constexpr Role NextRole(Crew const& crew, std::uint32_t size)
{
    if (crew.tanks < (size >= 10 ? 2u : 1u))
        return Role::Tank;
    if (crew.healers < (size + 4) / 5)
        return Role::Healer;
    return Role::Damage;
}

// The seats a call may fill: the raid's forty, the configured number of bots, and who is there already.
constexpr std::uint32_t SeatsToFill(std::uint32_t members, std::uint32_t called, std::uint32_t maxBots)
{
    std::uint32_t const raid = members < 40 ? 40 - members : 0;
    std::uint32_t const own = called < maxBots ? maxBots - called : 0;
    return raid < own ? raid : own;
}

enum class End : std::uint8_t { None, BossDead, BossGone, CallerLeft, Timeout };

struct Facts
{
    bool bossFound = true;
    bool bossAlive = true;
    bool callerNear = true;           // in the world, on the boss's map, in reach
    std::uint32_t ageSeconds = 0;
    std::uint32_t awaySeconds = 0;    // how long callerNear has been false
    std::uint32_t deadSeconds = 0;    // how long the boss has been dead
};

// A dead boss leaves the crew a moment for the loot rolls; a caller who runs back from the graveyard keeps his crew.
constexpr End Judge(Facts const& facts, std::uint32_t timeoutSeconds)
{
    if (facts.bossFound && !facts.bossAlive)
        return facts.deadSeconds >= 90 ? End::BossDead : End::None;
    if (facts.ageSeconds >= timeoutSeconds)
        return End::Timeout;
    if (!facts.callerNear)
        return facts.awaySeconds >= 180 ? End::CallerLeft : End::None;
    return facts.bossFound ? End::None : End::BossGone;
}
}
