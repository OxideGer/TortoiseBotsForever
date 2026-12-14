#include "host/ext/TbExt.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1

#include "host/TbAddonChannel.h"
#include "host/player/TbPlayerCmd.h"

#include "Player.h"
#include "ScriptMgr.h"

namespace TortoiseBots::ext
{
namespace
{
class tortoisebots_ext_config : public WorldScript
{
public:
    tortoisebots_ext_config() : WorldScript("tortoisebots_ext_config") { }

    void OnConfigLoad(bool /*reload*/) override
    {
        LoadCreatorConfig();
        LoadRemoteConfig();
        LoadSelfConfig();
        LoadLifeConfig();
        LoadWorldBossConfig();
    }
};
}

Player* RequireBot(Player* caller, std::string_view verb, std::string_view name, player::Tier tier)
{
    if (!caller || name.empty())
    {
        addon::Err(caller, verb, "usage", "name a bot");
        return nullptr;
    }
    Player* bot = nullptr;
    std::string code;
    if (!player::ResolveBot(name, bot, code) || !bot)
    {
        addon::Err(caller, verb, code.empty() ? "not-found" : code,
            code == "not-a-bot" ? "that character is not a bot" : "that bot is not online");
        return nullptr;
    }
    switch (tier == player::Tier::Owner ? player::CallerOwnerOrHirerVerdict(caller, bot) : player::CallerVerdict(caller, bot, tier))
    {
        case player::Verdict::Allowed:
            return bot;
        case player::Verdict::InRun:
            addon::Err(caller, verb, "in-run", "that bot is busy with a dungeon run");
            return nullptr;
        case player::Verdict::NotABot:
            addon::Err(caller, verb, "not-a-bot", "that character is not a bot");
            return nullptr;
        case player::Verdict::NotYours:
            break;
    }
    addon::Err(caller, verb, "not-yours", "that is not your bot");
    return nullptr;
}

void AddScripts()
{
    new tortoisebots_ext_config();
    RegisterCreator();
    RegisterRaidQuote();
    RegisterRemote();
    RegisterQuestLog();
    RegisterGroupQueue();
    RegisterLanguage();
    RegisterSelf();
    RegisterWorldBoss();
    RegisterLegacy();
    RegisterProbe();
}
}

#else

namespace TortoiseBots::ext
{
void AddScripts() { }
}

#endif
