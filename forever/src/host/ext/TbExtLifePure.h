// When a pool bot's tie to a player ends for good. Core-free: forever/tools/test_ext_life.cpp runs these rules standalone.
#pragma once

namespace TortoiseBots::ext::life
{
// Who else has a claim on the bot. Any of these keeps its own release path.
struct Holders
{
    bool owned = false;             // an owner's alt
    bool hired = false;
    bool claimed = false;           // a claimed guild bot
    bool commanded = false;         // in a group a commander bound
    bool dungeonCrew = false;
    bool questBuddy = false;

    constexpr bool Any() const { return owned || hired || claimed || commanded || dungeonCrew || questBuddy; }
};

// The bot's master left the world: a free bot that only joined a player's party goes back to its own life at once. Waiting
// out the grace would make it follow the player again when he returns, without being asked.
constexpr bool ReleasesOnMasterLogout(bool enabled, bool freeLifeEndedByMaster, Holders const& holders)
{
    return enabled && freeLifeEndedByMaster && !holders.Any();
}

// A pool bot logs in without a master and leaves its party when it logs out, so a party it finds at login is one the
// database kept through a crash. The engine would take the player in it as the bot's master again.
constexpr bool LeavesStoredParty(bool poolBot, bool hasMaster, bool inGroup, Holders const& holders)
{
    return poolBot && !hasMaster && inGroup && !holders.Any();
}

// The binding is gone but nobody gave the free life back (the engine clears a master on its own): the bot would stand
// where it is until its next login.
constexpr bool ReturnsWithoutMaster(bool freeLifeEndedByMaster, bool hasMaster, bool inGroup, bool loggingOut, Holders const& holders)
{
    return freeLifeEndedByMaster && !hasMaster && !inGroup && !loggingOut && !holders.Any();
}
}
