#pragma once

// Which bot a host bot is, for the engine's pool-membership question (`RandomBotFacade::IsRandomBot`,
// `BotManager::IsRandomBot`). The legacy engine treats a pool bot specially: it triages its quest log, hands finished
// quests in at one instead of five, buys a vendor weapon upgrade, and refuses grey and war-effort quests. A hire, an
// owner's alt, a console `.tb login` and a free bot that is not the pool's keep the normal rules.
//
// Pure functions, unit-tested in tools/test_pool_bot_identity_policy.cpp. The host fills the flags from its own table
// (forever/src/TbBotMgr.h: IsBot, IsPoolBot, IsOwnedBot, IsFreeBot, MasterOf) and the hire ledger.

namespace TortoiseBots
{
struct BotIdentityFlags
{
    bool bot = false;        // a BotMgr entry: a character this module runs
    bool pool = false;       // logged in by the pool scheduler (BotMgr::IsPoolBot)
    bool owned = false;      // an owner's alt, `.bot add` (BotMgr::IsOwnedBot)
    bool free = false;       // free mode, no master (BotMgr::IsFreeBot)
    bool master = false;     // a master binding (BotMgr::MasterOf is not empty)
    bool hired = false;      // a hired companion (HireLifecycle::IsHired)
};

// The engine's answer to "is this a random bot": a host bot the pool scheduler logged in. A hire cannot carry the flag
// (its login is not the pool's), and neither can an owned alt or a free bot the pool did not start.
inline bool EngineAnswersPoolBot(BotIdentityFlags const& flags)
{
    return flags.bot && flags.pool;
}
}
