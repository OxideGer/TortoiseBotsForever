#include "host/ext/TbExt.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1

#include "host/ext/TbExtLife.h"
#include "host/ext/TbExtLifePure.h"

#include "TbBotMgr.h"
#include "host/TbH3.h"
#include "host/TbHostBotLfg.h"
#include "runtime/BotActivityLease.h"
#include "runtime/ClaimLifecycle.h"
#include "runtime/CommandedGroupQuery.h"
#include "runtime/HireLifecycle.h"

#include "Config.h"
#include "Log.h"
#include "Player.h"

namespace TortoiseBots::ext
{
namespace
{
bool releaseOnLogout = true;

life::Holders HoldersOf(Player* bot)
{
    ObjectGuid const guid = bot->GetGUID();
    life::Holders holders;
    holders.owned = BotMgr::Instance().IsOwnedBot(guid);
    holders.hired = HireLifecycle::Instance().IsHired(guid);
    holders.claimed = ClaimLifecycle::Instance().IsClaimed(uint32(guid.GetCounter()));
    holders.commanded = BotCommands::IsInCommandedGroup(bot) || !h3::CommanderGuid(guid).IsEmpty();
    holders.dungeonCrew = botlfg::IsCrewMember(guid) ||
        BotActivityLeaseManager::Instance().GetActivity(guid.GetCounter()) == BotActivity::Dungeon;
    holders.questBuddy = BotMgr::Instance().IsQuestBuddy(guid);
    return holders;
}
}

void LoadLifeConfig()
{
    releaseOnLogout = sConfigMgr->GetBoolDefault("TortoiseBots.Life.ReleaseOnLogout", true);
}

bool ReleasesOnMasterLogout(Player* bot)
{
    return bot && life::ReleasesOnMasterLogout(releaseOnLogout, BotMgr::Instance().FreeLifeEndedByMaster(bot->GetGUID()), HoldersOf(bot));
}

bool ReturnsWithoutMaster(Player* bot, bool loggingOut)
{
    BotMgr const& manager = BotMgr::Instance();
    if (!bot || !manager.FreeLifeEndedByMaster(bot->GetGUID()))
        return false;
    return life::ReturnsWithoutMaster(true, !manager.MasterOf(bot->GetGUID()).IsEmpty(), bot->GetGroup() != nullptr,
        loggingOut, HoldersOf(bot));
}

void LeaveStoredParty(Player* bot)
{
    BotMgr const& manager = BotMgr::Instance();
    if (!bot || !life::LeavesStoredParty(manager.IsPoolBot(bot->GetGUID()), !manager.MasterOf(bot->GetGUID()).IsEmpty(),
        bot->GetGroup() != nullptr, HoldersOf(bot)))
        return;
    bot->RemoveFromGroup(GROUP_REMOVEMETHOD_LEAVE);
    TC_LOG_INFO("tortoisebots", "pool bot {} left the party the database still had for it", bot->GetName());
}
}

#endif
