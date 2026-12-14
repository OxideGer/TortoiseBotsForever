// The end of a pool bot's tie to a player (rules: TbExtLifePure.h). Called by BotMgr and the login hook, world thread only.
#pragma once

class Player;

namespace TortoiseBots::ext
{
bool ReleasesOnMasterLogout(Player* bot);
bool ReturnsWithoutMaster(Player* bot, bool loggingOut);
void LeaveStoredParty(Player* bot);
}
